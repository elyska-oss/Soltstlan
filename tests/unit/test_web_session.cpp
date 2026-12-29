#include <gtest/gtest.h>
#include <src/web_ui_session.h>

namespace {
  using namespace std::chrono_literals;

  TEST(WebSession, LoginAndLogoutUseTheSameProtectedCookie) {
    confighttp::web_session_t session;
    const auto header = session.start("fixture");
    const auto pair = header.substr(0, header.find(';'));
    ASSERT_TRUE(pair.starts_with("soltstlan_session="));
    EXPECT_TRUE(header.ends_with("; Path=/; Secure; HttpOnly; SameSite=Strict; Max-Age=1296000"));
    EXPECT_TRUE(session.accepts("theme=dark; " + pair + "; other=value", "fixture"));
    EXPECT_FALSE(session.accepts("other_" + pair, "fixture"));
    EXPECT_FALSE(session.accepts("", "fixture"));
    EXPECT_FALSE(session.accepts(pair, "changed"));

    EXPECT_EQ(session.end(), "soltstlan_session=; Path=/; Secure; HttpOnly; SameSite=Strict; Max-Age=0");
    EXPECT_FALSE(session.accepts(pair, "fixture"));
  }

  TEST(WebSession, NewLoginReplacesOldSessionAndExpiryIsAbsolute) {
    confighttp::web_session_t session;
    const auto now = std::chrono::steady_clock::now();
    const auto first = session.start("fixture", now);
    const auto second = session.start("fixture", now);
    EXPECT_FALSE(session.accepts(first, "fixture", now));
    EXPECT_TRUE(session.accepts(second, "fixture", now + 15 * 24h - 1s));
    EXPECT_FALSE(session.accepts(second, "fixture", now + 15 * 24h));
  }
}  // namespace
