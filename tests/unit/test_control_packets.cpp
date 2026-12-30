#include "../tests_common.h"

#include <array>
#include <cstdint>
#include <openssl/err.h>
#include <src/crypto.h>
#include <src/stream.h>
#include <vector>

TEST(ControlPackets, RequireCompleteTypeBeforeReadingPayload) {
  const std::uint8_t bytes[] {0, 1, 2};
  EXPECT_FALSE(stream::control_type({}));
  EXPECT_FALSE(stream::control_type({bytes, 1}));
  EXPECT_TRUE(stream::control_type({bytes + 1, 2}));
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
