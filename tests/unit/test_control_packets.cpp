#include "../tests_common.h"

#include <src/stream.h>

TEST(ControlPackets, RequireCompleteTypeBeforeReadingPayload) {
  const std::uint8_t bytes[] {0, 1, 2};
  EXPECT_FALSE(stream::control_type({}));
  EXPECT_FALSE(stream::control_type({bytes, 1}));
  EXPECT_TRUE(stream::control_type({bytes + 1, 2}));
}
