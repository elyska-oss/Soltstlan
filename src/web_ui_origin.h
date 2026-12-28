#pragma once

#include "network.h"

namespace confighttp {
  // Apply the same origin policy to setup, login, authenticated APIs, static
  // resources and fallback responses. Only the socket peer determines scope.
  template<class Server, class Deny>
  void restrict_origins(Server &server, net::net_e scope, Deny deny) {
    const auto protect = [scope, deny](auto &methods) {
      for (auto &[method, handler] : methods) {
        handler = [scope, deny, action = std::move(handler)](auto response, auto request) {
          const auto peer = net::addr_to_normalized_string(request->remote_endpoint().address());
          if (net::from_address(peer) > scope) {
            deny(response, peer);
            return;
          }
          action(response, request);
        };
      }
    };
    for (auto &[route, methods] : server.resource) {
      protect(methods);
    }
    protect(server.default_resource);
  }
}  // namespace confighttp
