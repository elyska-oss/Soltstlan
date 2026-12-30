#include "../tests_common.h"

#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <openssl/err.h>
#include <span>
#include <src/crypto.h>
#include <src/nvhttp.h>
#include <src/rtsp_validation.h>
#include <src/stream.h>
#include <src/stream_packet_validation.h>
#include <string>
#include <string_view>
#include <vector>

TEST(ControlPackets, RequireCompleteTypeBeforeReadingPayload) {
  const std::uint8_t bytes[] {0, 1, 2};
  EXPECT_FALSE(stream::control_type({}));
  EXPECT_FALSE(stream::control_type({bytes, 1}));
  EXPECT_TRUE(stream::control_type({bytes + 1, 2}));
}

TEST(ControlPackets, BoundEncryptedPayloadAfterStrippingType) {
  std::array<std::uint8_t, 31> bytes {1, 0, 24, 0, 0x78, 0x56, 0x34, 0x12};
  const auto type = stream::control_type(bytes);
  ASSERT_TRUE(type);
  auto payload = std::span {bytes}.subspan(sizeof(*type));
  for (std::size_t size = 0; size < 26; ++size) {
    EXPECT_FALSE(stream::parse_encrypted_control_packet(payload.first(size)));
  }

  payload[0] = 23;
  EXPECT_FALSE(stream::parse_encrypted_control_packet(payload));
  payload[0] = 24;
  const auto minimum = stream::parse_encrypted_control_packet(payload);
  ASSERT_TRUE(minimum);
  EXPECT_EQ(minimum->seq, 0x12345678u);
  EXPECT_EQ(minimum->tagged_cipher.data(), bytes.data() + 8);
  EXPECT_EQ(minimum->tagged_cipher.size(), 20u);

  payload[0] = 27;
  EXPECT_TRUE(stream::parse_encrypted_control_packet(payload));
  payload[0] = 28;
  EXPECT_FALSE(stream::parse_encrypted_control_packet(payload));
  payload[0] = payload[1] = 0xff;
  EXPECT_FALSE(stream::parse_encrypted_control_packet(payload));
}

TEST(ControlPackets, RequireCompleteDecryptedHeader) {
  const std::uint8_t bytes[] {0x06, 0x02, 1, 0, 0xab};
  for (std::size_t size = 0; size < 4; ++size) {
    EXPECT_FALSE(stream::parse_decrypted_control_header({bytes, size}));
  }
  const auto header = stream::parse_decrypted_control_header(bytes);
  ASSERT_TRUE(header);
  EXPECT_EQ(header->type, 0x0206);
  ASSERT_EQ(header->payload.size(), 1u);
  EXPECT_EQ(header->payload.front(), 0xab);
}

TEST(ControlPackets, RequireCompleteUnalignedFrameReports) {
  alignas(8) const std::uint8_t bytes[] {0, 1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0};
  const auto payload = std::span {bytes}.subspan(1);
  for (std::size_t size = 0; size < payload.size(); ++size) {
    EXPECT_FALSE(stream::parse_loss_stats(payload.first(size)));
    EXPECT_FALSE(stream::parse_invalidate_ref_frames(payload.first(size)));
  }
  const auto stats = stream::parse_loss_stats(payload);
  ASSERT_TRUE(stats);
  EXPECT_EQ(stats->count, 1);
  EXPECT_EQ(stats->t, 2);
  EXPECT_EQ(stats->lastGoodFrame, 4);
  const auto frames = stream::parse_invalidate_ref_frames(payload);
  ASSERT_TRUE(frames);
  EXPECT_EQ(frames->firstFrame, 0x200000001LL);
  EXPECT_EQ(frames->lastFrame, 0x400000003LL);
}

TEST(ControlPackets, BoundLegacyInputToDeclaredBigEndianLength) {
  std::array<std::uint8_t, 37> bytes {0, 0, 0, 16};
  for (std::size_t size = 0; size < 20; ++size) {
    EXPECT_FALSE(stream::parse_legacy_input_data({bytes.data(), size}));
  }
  EXPECT_TRUE(stream::parse_legacy_input_data({bytes.data(), 20}));
  bytes[3] = 15;
  EXPECT_FALSE(stream::parse_legacy_input_data(bytes));
  bytes[3] = 32;
  bytes[35] = 0x12;
  bytes[36] = 0x34;
  const auto cipher = stream::parse_legacy_input_data(bytes);
  ASSERT_TRUE(cipher);
  ASSERT_EQ(cipher->size(), 32u);
  EXPECT_EQ(cipher->data(), bytes.data() + 4);
  EXPECT_EQ(cipher->last<16>().back(), 0x12);

  bytes[3] = 34;
  EXPECT_FALSE(stream::parse_legacy_input_data(bytes));
  bytes.fill(0xff);
  EXPECT_FALSE(stream::parse_legacy_input_data(bytes));
  bytes[0] = 0x7f;
  EXPECT_FALSE(stream::parse_legacy_input_data(bytes));
}

TEST(ControlPackets, RequireCompleteGcmTagEvenForEmptyMessages) {
  crypto::cipher::gcm_t cipher {crypto::aes_t(16), false};
  crypto::aes_t iv(12);
  std::vector<std::uint8_t> plaintext;
  std::array<std::uint8_t, crypto::cipher::tag_size> tag {};
  ASSERT_EQ(cipher.encrypt({}, tag.data(), &iv), 0);
  const auto *data = reinterpret_cast<const char *>(tag.data());
  for (std::size_t size = 0; size < tag.size(); ++size) {
    EXPECT_EQ(cipher.decrypt({data, size}, plaintext, &iv), -1);
  }
  EXPECT_EQ(cipher.decrypt({data, tag.size()}, plaintext, &iv), 0);
  EXPECT_TRUE(plaintext.empty());
}

TEST(ControlPackets, ReportCipherReinitializationErrors) {
  // A context without a selected cipher cannot be reinitialized with just an IV.
  crypto::cipher::gcm_t gcm {crypto::aes_t(16), false};
  gcm.decrypt_ctx.reset(EVP_CIPHER_CTX_new());
  ASSERT_TRUE(gcm.decrypt_ctx);
  crypto::aes_t iv(16);
  std::vector<std::uint8_t> plaintext;
  const std::array<char, crypto::cipher::tag_size> tag {};
  EXPECT_EQ(gcm.decrypt({tag.data(), tag.size()}, plaintext, &iv), -1);
  ERR_clear_error();

  crypto::cipher::cbc_t cbc {crypto::aes_t(16)};
  cbc.encrypt_ctx.reset(EVP_CIPHER_CTX_new());
  ASSERT_TRUE(cbc.encrypt_ctx);
  std::array<std::uint8_t, 16> ciphertext {};
  EXPECT_EQ(cbc.encrypt("audio", ciphertext.data(), &iv), -1);
  ERR_clear_error();
}

TEST(RtspValidation, ExtractSetupStreamTypeOnlyAfterEquals) {
  using rtsp_stream::parse_setup_stream_type;
  EXPECT_TRUE(parse_setup_stream_type({}).empty());
  EXPECT_TRUE(parse_setup_stream_type("audio").empty());
  EXPECT_TRUE(parse_setup_stream_type("streamid=").empty());
  EXPECT_TRUE(parse_setup_stream_type("streamid=/0").empty());
  EXPECT_EQ(parse_setup_stream_type("streamid=audio/0/0"), "audio");
  EXPECT_EQ(parse_setup_stream_type("streamid=video"), "video");
  EXPECT_EQ(parse_setup_stream_type("streamid=control/13/0"), "control");
}

TEST(RtspValidation, BoundEncryptedPayloadByRemainingCapacity) {
  using rtsp_stream::encrypted_rtsp_payload_fits;
  EXPECT_FALSE(encrypted_rtsp_payload_fits(24, 0, 23));
  EXPECT_FALSE(encrypted_rtsp_payload_fits(24, 0, 24));
  EXPECT_TRUE(encrypted_rtsp_payload_fits(24, 2023, 2048));
  EXPECT_FALSE(encrypted_rtsp_payload_fits(24, 2024, 2048));
  EXPECT_FALSE(encrypted_rtsp_payload_fits(24, 0x7fffffff, 2048));
  EXPECT_FALSE(encrypted_rtsp_payload_fits(SIZE_MAX - 1, UINT32_MAX, SIZE_MAX));
}

TEST(RtspValidation, FindHeaderTerminatorAcrossPlaintextReads) {
  constexpr std::string_view message = "CSeq: 1\r\n\r\nbody";
  constexpr auto header_end = message.size() - 4;
  for (std::size_t split = 0; split < header_end; ++split) {
    EXPECT_EQ(rtsp_stream::find_rtsp_header_end(message.substr(0, split), 0), std::string_view::npos);
    EXPECT_EQ(rtsp_stream::find_rtsp_header_end(message, split), header_end);
  }
}

TEST(RtspValidation, SkipInvalidRatesAndRoundWarpFactor) {
  using rtsp_stream::compute_warp_factor;
  EXPECT_EQ(compute_warp_factor(60, 0), 0u);
  EXPECT_EQ(compute_warp_factor(60, -1), 0u);
  EXPECT_EQ(compute_warp_factor(0, 60000), 0u);
  EXPECT_EQ(compute_warp_factor(-1, 60000), 0u);
  EXPECT_EQ(compute_warp_factor(60, 59940), 1u);
  EXPECT_EQ(compute_warp_factor(90, 60000), 2u);
  EXPECT_EQ(compute_warp_factor(240, 60000), 4u);
  EXPECT_EQ(compute_warp_factor(INT_MAX, INT_MAX), 1000u);
}

TEST(ClientNegotiation, BoundSurroundParametersBeforeAdvertisingInSdp) {
  crypto::named_cert_t client {};
  client.uuid = "surround-test";
  const auto launch = [&](const std::string &params) {
    const nvhttp::args_t args {
      {"rikey", std::string(32, '0')},
      {"rikeyid", "1"},
      {"mode", "1920x1080x60"},
      {"surroundParams", params}
    };
    return nvhttp::make_launch_session(false, false, args, &client)->surround_params;
  };

  EXPECT_EQ(launch("642012345"), "642012345");
  EXPECT_EQ(launch("85301234567"), "85301234567");
  std::string controls;
  for (int ch = 0; ch < 32; ++ch) {
    controls.push_back(static_cast<char>(ch));
  }
  controls.push_back(0x7f);
  EXPECT_TRUE(launch(controls).empty());
  EXPECT_EQ(launch("642" + controls + "012345"), "642012345");
  EXPECT_EQ(launch(std::string(65, '1')), std::string(64, '1'));
}
