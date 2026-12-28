#include "../tests_common.h"

#include <functional>
#include <map>
#include <src/web_ui_origin.h>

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
}  // namespace
