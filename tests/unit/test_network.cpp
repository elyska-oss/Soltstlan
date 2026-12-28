/**
 * @file tests/unit/test_network.cpp
 * @brief Test src/network.*
 */
#include "../tests_common.h"
#include "../fixtures/moonlight_sdp.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <sstream>

#include <src/config.h>
#include <src/network.h>
#include <src/nvhttp.h>
#include <src/rtsp.h>

struct MdnsInstanceNameTest: testing::TestWithParam<std::tuple<std::string, std::string>> {};

TEST_P(MdnsInstanceNameTest, Run) {
  auto [input, expected] = GetParam();
  ASSERT_EQ(net::mdns_instance_name(input), expected);
}

INSTANTIATE_TEST_SUITE_P(
  MdnsInstanceNameTests,
  MdnsInstanceNameTest,
  testing::Values(
    std::make_tuple("shortname-123", "shortname-123"),
    std::make_tuple("space 123", "space-123"),
    std::make_tuple("hostname.domain.test", "hostname"),
    std::make_tuple("&", "Soltstlan"),
    std::make_tuple("", "Soltstlan"),
    std::make_tuple("😁", "Soltstlan"),
    std::make_tuple(std::string(128, 'a'), std::string(63, 'a'))
  )
);

TEST(SecurityDefaults, AddressScopeAndEncryption) {
  EXPECT_EQ(net::from_enum_string(config::nvhttp.origin_web_ui_allowed), net::PC);
  EXPECT_FALSE(config::sunshine.flags[config::flag::UPNP]);
  for (auto family : {net::IPV4, net::BOTH}) {
    EXPECT_EQ(net::web_ui_bind_address(net::PC, family), "127.0.0.1");
    EXPECT_EQ(net::web_ui_bind_address(net::LAN, family), net::af_to_any_address_string(family));
  }
  EXPECT_EQ(net::from_address("127.0.0.1"), net::PC);
  EXPECT_EQ(net::from_address("::ffff:127.0.0.1"), net::PC);
  EXPECT_GT(net::from_address("192.168.1.2"), net::PC);
  EXPECT_GT(net::from_address("203.0.113.1"), net::PC);
  for (auto address : {"192.168.1.2", "203.0.113.1"}) {
    EXPECT_EQ(net::encryption_mode_for_address(boost::asio::ip::make_address(address)), config::ENCRYPTION_MODE_MANDATORY);
  }
}

TEST(SecurityDefaults, PreserveExplicitLegacySettings) {
  auto settings = config::parse_config("origin_web_ui_allowed = lan\nlan_encryption_mode = 0 # old receiver\nwan_encryption_mode = 1\nupnp = disabled # 1 means enabled\n");
  auto web = config::nvhttp;
  auto media = config::stream;
  auto host = config::sunshine;
  config::apply_network_security(settings, web, media, host);
  EXPECT_EQ(web.origin_web_ui_allowed, "lan");
  EXPECT_EQ(media.lan_encryption_mode, config::ENCRYPTION_MODE_NEVER);
  EXPECT_EQ(media.wan_encryption_mode, config::ENCRYPTION_MODE_OPPORTUNISTIC);
  EXPECT_FALSE(host.flags[config::flag::UPNP]);

  auto legacy = config::parse_config("upnp = enabled\n");
  config::apply_network_security(legacy, web, media, host);
  EXPECT_TRUE(host.flags[config::flag::UPNP]);
}

TEST(SecurityDefaults, RequireRtspAudioAndVideoInMandatoryMode) {
  for (int mode = 0; mode <= 2; ++mode) {
    for (int flags = 0; flags < 8; ++flags) {
      EXPECT_EQ(config::stream_encryption_allowed(mode, flags & 1, flags & 2, flags & 4), mode != 2 || flags == 7);
    }
  }
}

TEST(SecurityDefaults, RequireAnExplicitCompatibilityModeAndParseFirewallPorts) {
  auto web = config::nvhttp;
  auto media = config::stream;
  auto host = config::sunshine;
  for (const auto value : {"# optional", "\"\"", "0x", "-0", "3", "0x10000", "1x", "4294967296"}) {
    SCOPED_TRACE(value);
    auto settings = config::parse_config(std::string("lan_encryption_mode = ") + value + "\nwan_encryption_mode = " + value + "\n");
    config::apply_network_security(settings, web, media, host);
    EXPECT_EQ(media.lan_encryption_mode, config::ENCRYPTION_MODE_MANDATORY);
    EXPECT_EQ(media.wan_encryption_mode, config::ENCRYPTION_MODE_MANDATORY);
  }
  auto legacy = config::parse_config("lan_encryption_mode = \"0\"\nwan_encryption_mode = 0x1\nport = \"0xC350\" # LAN\n");
  config::apply_network_security(legacy, web, media, host);
  EXPECT_EQ(media.lan_encryption_mode, config::ENCRYPTION_MODE_NEVER);
  EXPECT_EQ(media.wan_encryption_mode, config::ENCRYPTION_MODE_OPPORTUNISTIC);
  EXPECT_EQ(host.port, 50000);
  for (const auto port : {1019, 1029, 65514}) {
    auto settings = config::parse_config("port = " + std::to_string(port) + "\n");
    config::apply_network_security(settings, web, media, host);
    EXPECT_EQ(host.port, port);
  }
}

TEST(ClientNegotiation, DescribeEncryptionAttributes) {
  // Verify the on-wire values independently of the host's bit constants.
  for (auto [mode, supported, requested] : {std::tuple {0, 5, 1}, std::tuple {1, 7, 1}, std::tuple {2, 7, 7}}) {
    std::ostringstream attributes;
    rtsp_stream::describe_encryption(attributes, mode);
    EXPECT_EQ(attributes.str(), "a=x-ss-general.encryptionSupported:" + std::to_string(supported) +
                                  "\na=x-ss-general.encryptionRequested:" + std::to_string(requested) + "\n");
  }
}

TEST(ClientNegotiation, RequireEncryptedMediaAfterRtspSetup) {
  crypto::named_cert_t client {};
  client.uuid = "negotiation-test";
  client.grant = crypto::client_grant_t {crypto::PERM::_default};
  nvhttp::args_t query {
    {"rikey", "000102030405060708090a0b0c0d0e0f"},
    {"rikeyid", "1"},
    {"mode", "1920x1080x60"},
    {"appid", "1"},
    {"corever", "1"}
  };
  const auto moonlight = nvhttp::make_launch_session(false, false, query, &client);
  query.emplace("appuuid", "test-game");
  query.emplace("scaleFactor", "75");
  const auto artemis = nvhttp::make_launch_session(false, false, query, &client);
  query.erase("corever");
  const auto legacy = nvhttp::make_launch_session(false, false, query, &client);

  // Rows are host modes. Columns are client preferences none/audio/video/both.
  // Wire flags are control=1, video=2, audio=4.
  constexpr std::uint32_t expected[3][4] {{1, 5, 1, 5}, {1, 5, 3, 7}, {7, 7, 7, 7}};
  for (int mode = 0; mode <= 2; ++mode) {
    SCOPED_TRACE(mode);
    std::ostringstream offer;
    rtsp_stream::describe_encryption(offer, mode);
    unsigned supported, requested;
    ASSERT_EQ(std::sscanf(offer.str().c_str(), "a=x-ss-general.encryptionSupported:%u\na=x-ss-general.encryptionRequested:%u",
                          &supported, &requested), 2);
    for (unsigned preference = 0; preference < 4; ++preference) {
      SCOPED_TRACE(preference);
      int length = 0;
      std::unique_ptr<char, decltype(&std::free)> sdp {
        generate_moonlight_sdp(supported, requested, preference, &length), &std::free
      };
      ASSERT_TRUE(sdp);
      ASSERT_GT(length, 0);
      const auto attributes = rtsp_stream::parse_announce_attributes({sdp.get(), static_cast<std::size_t>(length)});
      const auto flags = rtsp_stream::announced_encryption(attributes);
      EXPECT_EQ(flags, expected[mode][preference]);
      EXPECT_EQ(attributes.at("x-nv-video[0].packetSize"), (flags & 2) ? "1360" : "1392");
      EXPECT_TRUE(rtsp_stream::media_encryption_allowed(mode, *moonlight, flags));
      EXPECT_TRUE(rtsp_stream::media_encryption_allowed(mode, *artemis, flags));
      EXPECT_EQ(rtsp_stream::media_encryption_allowed(mode, *legacy, flags), mode != 2);
      for (auto address : {"192.168.1.55", "203.0.113.7"}) {
        const int policy = net::encryption_mode_for_address(boost::asio::ip::make_address(address));
        EXPECT_EQ(rtsp_stream::media_encryption_allowed(policy, *moonlight, flags), flags == 7);
        EXPECT_EQ(rtsp_stream::media_encryption_allowed(policy, *artemis, flags), flags == 7);
      }
    }
  }

  // Incomplete media flags remain insufficient even on encrypted RTSP.
  for (auto payload : {"v=0\r\n", "a=x-ss-general.encryptionEnabled:1 \r\n",
                       "a=x-ss-general.encryptionEnabled:3 \r\n", "a=x-ss-general.encryptionEnabled:5 \r\n",
                       "a=x-nv-general.featureFlags:167 \r\n"}) {
    const auto enabled = rtsp_stream::announced_encryption(rtsp_stream::parse_announce_attributes(payload));
    EXPECT_FALSE(rtsp_stream::media_encryption_allowed(config::ENCRYPTION_MODE_MANDATORY, *moonlight, enabled));
    EXPECT_TRUE(rtsp_stream::media_encryption_allowed(config::ENCRYPTION_MODE_OPPORTUNISTIC, *legacy, enabled));
    EXPECT_TRUE(rtsp_stream::media_encryption_allowed(config::ENCRYPTION_MODE_NEVER, *legacy, enabled));
  }

  // Some clients signal audio separately using the legacy NVIDIA bit.
  const auto mixed = rtsp_stream::parse_announce_attributes(
    "a=x-ss-general.encryptionEnabled:3 \r\na=x-nv-general.featureFlags:167 \r\n");
  EXPECT_TRUE(rtsp_stream::media_encryption_allowed(config::ENCRYPTION_MODE_MANDATORY, *artemis,
                                                   rtsp_stream::announced_encryption(mixed)));
}
