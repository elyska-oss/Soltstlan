#include "../tests_common.h"

#include <functional>
#include <map>
#include <src/web_ui_origin.h>
#include <src/web_ui_rate_limit.h>

namespace {
  struct request_t {
    boost::asio::ip::tcp::endpoint peer;

    auto remote_endpoint() const {
      return peer;
    }
  };

  using methods_t = std::map<std::string, std::function<void(int *, const request_t *)>>;
  struct server_t {
    std::map<std::string, methods_t> resource;
    methods_t default_resource;
  };

  TEST(WebOrigin, ScopeAppliesBeforeEveryHandler) {
    for (auto scope : {net::PC, net::LAN, net::WAN}) {
      server_t server;
      const auto serve = [](int *status, const request_t *) { *status = 200; };
      server.resource["/welcome"]["GET"] = serve;
      server.resource["/api/login"]["POST"] = serve;
      server.resource["/api/password"]["POST"] = serve;
      server.resource["/api/pin"]["GET"] = serve;
      server.resource["/api/pin"]["POST"] = serve;
      server.resource["/assets/test.js"]["GET"] = serve;
      server.default_resource["GET"] = serve;
      confighttp::restrict_origins(server, scope, [](int *status, const std::string &) { *status = 403; });
      for (auto [address, origin] : {std::pair {"127.0.0.1", net::PC}, {"::1", net::PC}, {"::ffff:127.0.0.1", net::PC},
                                   {"10.1.2.3", net::LAN}, {"::ffff:192.168.1.20", net::LAN}, {"fd00::1", net::LAN},
                                   {"203.0.113.1", net::WAN}, {"2001:db8::1", net::WAN}}) {
        SCOPED_TRACE(address);
        const request_t request {{boost::asio::ip::make_address(address), 12345}};
        const auto check = [&](const methods_t &methods) {
          for (const auto &[method, handler] : methods) {
            int status = 0;
            handler(&status, &request);
            EXPECT_EQ(status, origin <= scope ? 200 : 403) << method;
          }
        };
        for (const auto &[route, methods] : server.resource) {
          SCOPED_TRACE(route);
          check(methods);
        }
        check(server.default_resource);
      }
    }
  }

  TEST(WebOrigin, LoginFailuresUseNormalizedAddressesAndOneSharedAccount) {
    using namespace std::chrono_literals;
    confighttp::login_rate_limiter_t limiter;
    const auto now = std::chrono::steady_clock::time_point {};
    for (const auto *address : {"192.168.1.2", "::ffff:192.168.1.2", "192.168.1.3", "fd00::1"}) {
      const auto peer = net::addr_to_normalized_string(boost::asio::ip::make_address(address));
      EXPECT_EQ(limiter.record_failure(peer, now), 0s);
    }
    EXPECT_EQ(limiter.tracked_peers(), 3u);
    EXPECT_EQ(limiter.record_failure("127.0.0.1", now), 30s);
    EXPECT_EQ(limiter.retry_after("192.168.1.9", now + 1ms), 30s);
    EXPECT_EQ(limiter.retry_after("192.168.1.9", now + 30s), 0s);
    EXPECT_EQ(limiter.record_failure("192.168.1.9", now + 30s), 60s);
    limiter.reset();
    EXPECT_EQ(limiter.retry_after("192.168.1.9", now + 30s), 0s);
    EXPECT_EQ(limiter.tracked_peers(), 0u);
  }
}  // namespace
