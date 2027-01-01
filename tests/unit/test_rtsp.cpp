/**
 * @file tests/unit/test_rtsp.cpp
 * @brief Test src/rtsp.*
 */

// test includes
#include "../tests_common.h"

// standard includes
#include <chrono>
#include <optional>

// lib includes
#include <boost/asio.hpp>

// local includes
#include <src/rtsp.h>

namespace rtsp_stream {
  /**
   * @brief Drive the listener after a simulated accept failure.
   * @param ec Completion error to inject.
   * @param probe Client check run on a private loopback listener.
   */
  void test_accept_error(const boost::system::error_code &ec, void (*probe)(boost::asio::io_context &, boost::asio::ip::tcp::endpoint));

  /**
   * @brief Check shutdown with a pending retry.
   * @return True if the listener closes without another accept.
   */
  bool test_shutdown_during_retry();
}  // namespace rtsp_stream

/**
 * @brief After an accept failure the idle server must accept and close successive clients.
 */
TEST(RtspAcceptTest, ResumesAcceptingAfterInvalidArgument) {
  using namespace std::chrono_literals;
  using boost::asio::ip::tcp;
  rtsp_stream::test_accept_error(boost::asio::error::invalid_argument, [](boost::asio::io_context &io, tcp::endpoint endpoint) {
    ASSERT_FALSE(io.stopped());
    for (int i = 0; i < 2; ++i) {
      tcp::socket client {io};
      client.connect(endpoint);
      char byte {};
      std::optional<boost::system::error_code> result;
      client.async_read_some(boost::asio::buffer(&byte, 1), [&result](auto ec, auto) {
        result = ec;
      });
      const auto deadline = std::chrono::steady_clock::now() + 2s;
      while (!result) {
        ASSERT_EQ(io.run_one_until(deadline), 1u);
      }
      EXPECT_EQ(*result, boost::asio::error::eof);
    }
  });
}

/**
 * @brief Cancelling an accept during shutdown must not schedule a retry.
 */
TEST(RtspAcceptTest, DoesNotRetryCancelledAccept) {
  rtsp_stream::test_accept_error(boost::asio::error::operation_aborted, [](boost::asio::io_context &io, boost::asio::ip::tcp::endpoint) {
    EXPECT_EQ(io.run_one_for(std::chrono::seconds(1)), 0u);
    EXPECT_TRUE(io.stopped());
  });
}

/**
 * @brief Shutdown must cancel a pending retry and close the acceptor on the handler side.
 */
TEST(RtspAcceptTest, ShutdownCancelsPendingRetry) {
  EXPECT_TRUE(rtsp_stream::test_shutdown_during_retry());
}

TEST(RtspAnnounceAttributesTest, DefaultsAndParsesClientRefreshRateX100) {
  const auto defaulted = rtsp_stream::parse_announce_attributes("a=x-nv-video[0].maxFPS:60\r\n");
  ASSERT_TRUE(defaulted.contains("x-nv-video[0].clientRefreshRateX100"));
  EXPECT_EQ(defaulted.at("x-nv-video[0].clientRefreshRateX100"), "0");

  const auto explicit_rate = rtsp_stream::parse_announce_attributes(
    "a=x-nv-video[0].maxFPS:60\r\n"
    "a=x-nv-video[0].clientRefreshRateX100:5994\r\n"
  );
  ASSERT_TRUE(explicit_rate.contains("x-nv-video[0].clientRefreshRateX100"));
  EXPECT_EQ(explicit_rate.at("x-nv-video[0].clientRefreshRateX100"), "5994");
}
