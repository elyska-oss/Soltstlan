/**
 * @file src/nvhttp.h
 * @brief Declarations for the nvhttp (GameStream) server.
 */
// macros
#pragma once

// standard includes
#include <chrono>
#include <cstdint>
#include <functional>
#include <list>
#include <optional>
#include <string>
#include <string_view>

// lib includes
#include <boost/property_tree/ptree.hpp>
#include <nlohmann/json.hpp>
#include <Simple-Web-Server/server_https.hpp>

// local includes
#include "crypto.h"
#include "rtsp.h"
#include "thread_safe.h"

using namespace std::chrono_literals;

/**
 * @brief Contains all the functions and variables related to the nvhttp (GameStream) server.
 */
namespace nvhttp {

  /**
   * @brief The clock, the pause and the stop signal of a probe retry, passed in so tests can fake them.
   */
  struct probe_wait_t {
    std::function<std::chrono::steady_clock::time_point()> now;  ///< Current time.
    std::function<void(std::chrono::milliseconds)> sleep;  ///< Pauses for a duration, or less once cancelled.
    std::function<bool()> cancelled;  ///< Whether to stop trying (Sunshine is shutting down).
  };

  /**
   * @brief Run a probe until it succeeds, trying again until a deadline after it fails.
   *
   * Used before a stream starts, with the encoder probe: a display that was off (power saving) when the request
   * arrived may still be lighting up, woken by something reacting to that same request.
   *
   * The probe always runs once unless already cancelled, even past the deadline. A pause never goes past the
   * deadline: the last one is cut to the time left, and one more attempt follows it. Cancelling stops the
   * retry before the next attempt, and a probe that succeeds after the cancellation is not accepted.
   *
   * @param probe Returns `0` once it succeeds.
   * @param deadline When to stop trying.
   * @param interval Pause between attempts.
   * @param wait Clock, pause and stop signal.
   * @return `0` once the probe succeeds, `-1` if it still fails at the deadline or the retry was cancelled.
   */
  int probe_until_ready(
    const std::function<int()> &probe,
    std::chrono::steady_clock::time_point deadline,
    std::chrono::milliseconds interval,
    const probe_wait_t &wait
  );

  /**
   * @brief Run an encoder probe, and once more if a display appeared while it ran.
   *
   * With every display off, the encoders tried first fail for want of a display. If one lights up
   * partway through, a later encoder passes, usually the software one, so the result can't be
   * trusted: the probe runs again with the display there.
   *
   * @param probe The probe. Returns `0` when an encoder works.
   * @param has_display Whether any display can be captured now.
   * @return The result of the last run of the probe.
   */
  int probe_again_if_display_appeared(const std::function<int()> &probe, const std::function<bool()> &has_display);

  /**
   * @brief Probe before a stream: probe_until_ready(), run again if a display appeared meanwhile, in one wait.
   *
   * Both runs share one deadline, set when this is called. A second run with no time left makes a single
   * attempt and does not pause.
   *
   * @param probe Returns `0` once it succeeds.
   * @param has_display Whether any display can be captured now.
   * @param wait_time How long to keep trying, both runs together.
   * @param interval Pause between attempts.
   * @param wait Clock, pause and stop signal.
   * @return `0` once the last run of the probe succeeds, `-1` otherwise.
   */
  int probe_for_stream(
    const std::function<int()> &probe,
    const std::function<bool()> &has_display,
    std::chrono::milliseconds wait_time,
    std::chrono::milliseconds interval,
    const probe_wait_t &wait
  );

  using args_t = SimpleWeb::CaseInsensitiveMultimap;
  using cmd_list_t = std::list<crypto::command_entry_t>;

  /**
   * @brief The protocol version.
   * @details The version of the GameStream protocol we are mocking.
   * @note The negative 4th number indicates to Moonlight that this is Sunshine.
   */
  constexpr auto VERSION = "7.1.431.-1";

  /**
   * @brief The GFE version we are replicating.
   */
  constexpr auto GFE_VERSION = "3.23.0.74";

  /**
   * @brief The HTTP port, as a difference from the config port.
   */
  constexpr auto PORT_HTTP = 0;

  /**
   * @brief The HTTPS port, as a difference from the config port.
   */
  constexpr auto PORT_HTTPS = -5;

  /**
   * @brief Start the nvhttp server.
   * @examples
   * nvhttp::start();
   * @examples_end
   */
  void start();

  std::string
  get_arg(const args_t &args, const char *name, const char *default_value = nullptr);

  // Helper function to extract command entries
  cmd_list_t
  extract_command_entries(const nlohmann::json& j, const std::string& key);

  std::optional<crypto::PERM> parse_client_permissions(const nlohmann::json &value);

  bool rtsp_encryption_allowed(const rtsp_stream::launch_session_t &session, int encryption_mode);

  std::shared_ptr<rtsp_stream::launch_session_t>
  make_launch_session(bool host_audio, bool input_only, const args_t &args, const crypto::named_cert_t* named_cert_p);

  /**
   * @brief Setup the nvhttp server.
   * @param pkey
   * @param cert
   */
  void setup(const std::string &pkey, const std::string &cert);

#ifdef SUNSHINE_TESTS
  void load_state();
  crypto::p_named_cert_t paired_identity_for_test(const std::string &cert);
  std::vector<crypto::p_named_cert_t> take_paired_clients_for_test();
  void reset_pairing_sessions_for_test();
  bool has_pairing_session_for_test(const std::string &unique_id);
  void handle_pair_http_for_test(
    std::shared_ptr<typename SimpleWeb::ServerBase<SimpleWeb::HTTP>::Response> response,
    std::shared_ptr<typename SimpleWeb::ServerBase<SimpleWeb::HTTP>::Request> request
  );
#endif

  class SunshineHTTPS: public SimpleWeb::HTTPS {
  public:
    SunshineHTTPS(boost::asio::io_context &io_context, boost::asio::ssl::context &ctx):
        SimpleWeb::HTTPS(io_context, ctx) {
    }

    virtual ~SunshineHTTPS() {
      // Gracefully shutdown the TLS connection
      SimpleWeb::error_code ec;
      shutdown(ec);
    }
  };

  enum class PAIR_PHASE {
    NONE,  ///< Sunshine is not in a pairing phase
    GETSERVERCERT,  ///< Sunshine is in the get server certificate phase
    CLIENTCHALLENGE,  ///< Sunshine is in the client challenge phase
    SERVERCHALLENGERESP,  ///< Sunshine is in the server challenge response phase
    CLIENTPAIRINGSECRET  ///< Sunshine is in the client pairing secret phase
  };

  struct pair_session_t {
    struct {
      std::string uniqueID = {};
      std::string cert = {};
      std::string name = {};
    } client;

    std::unique_ptr<crypto::aes_t> cipher_key = {};
    std::vector<uint8_t> clienthash = {};

    std::string serversecret = {};
    std::string serverchallenge = {};

    struct {
      util::Either<
        std::shared_ptr<typename SimpleWeb::ServerBase<SimpleWeb::HTTP>::Response>,
        std::shared_ptr<typename SimpleWeb::ServerBase<SunshineHTTPS>::Response>>
        response;
      std::string salt = {};
    } async_insert_pin;

    /**
     * @brief used as a security measure to prevent out of order calls
     */
    PAIR_PHASE last_phase = PAIR_PHASE::NONE;
    std::string request_id;
    std::string peer_address;
    std::chrono::steady_clock::time_point deadline;

    bool awaiting_pin(std::string_view submitted_id, std::chrono::steady_clock::time_point now) const {
      return !request_id.empty() && submitted_id == request_id && now < deadline &&
             last_phase == PAIR_PHASE::NONE && async_insert_pin.salt.size() >= 32;
    }
  };

  /**
   * @brief removes the temporary pairing session
   * @param sess
   */
  void remove_session(const pair_session_t &sess);

  /**
   * @brief Evict an abandoned in-progress pairing session for a client.
   *
   * A fresh `getservercert` request from the same client means it abandoned its previous
   * handshake and started over: the phase machine never accepts `getservercert` twice for
   * one session, so the old handshake cannot resume. Evicting it lets the retry proceed
   * instead of failing with 409 until the session expires. Sessions still waiting for
   * operator PIN approval (`last_phase == NONE`) or belonging to another peer are left
   * untouched, so a pending approval or another client's handshake cannot be displaced.
   *
   * @param unique_id Client-provided pairing-session identifier.
   * @param peer_address Normalized remote address of the retrying client.
   * @return `true` when an in-progress session was evicted.
   */
  bool evict_abandoned_pair_session(const std::string &unique_id, std::string_view peer_address);

  /**
   * @brief Pair, phase 1
   *
   * Moonlight will send a salt and client certificate, we'll also need the user provided pin.
   *
   * PIN and SALT will be used to derive a shared AES key that needs to be stored
   * in order to be used to decrypt_symmetric in the next phases.
   *
   * At this stage we only have to send back our public certificate.
   */
  void getservercert(pair_session_t &sess, boost::property_tree::ptree &tree, const std::string &pin);

  /**
   * @brief Pair, phase 2
   *
   * Using the AES key that we generated in phase 1 we have to decrypt the client challenge,
   *
   * We generate a SHA256 hash with the following:
   *  - Decrypted challenge
   *  - Server certificate signature
   *  - Server secret: a randomly generated secret
   *
   * The hash + server_challenge will then be AES encrypted and sent as the `challengeresponse` in the returned XML
   */
  void clientchallenge(pair_session_t &sess, boost::property_tree::ptree &tree, const std::string &challenge);

  /**
   * @brief Pair, phase 3
   *
   * Moonlight will send back a `serverchallengeresp`: an AES encrypted client hash,
   * we have to send back the `pairingsecret`:
   * using our private key we have to sign the certificate_signature + server_secret (generated in phase 2)
   */
  void serverchallengeresp(pair_session_t &sess, boost::property_tree::ptree &tree, const std::string &encrypted_response);

  /**
   * @brief Pair, phase 4 (final)
   *
   * We now have to use everything we exchanged before in order to verify and finally pair the clients
   *
   * We'll check the client_hash obtained at phase 3, it should contain the following:
   *   - The original server_challenge
   *   - The signature of the X509 client_cert
   *   - The unencrypted client_pairing_secret
   * We'll check that SHA256(server_challenge + client_public_cert_signature + client_secret) == client_hash
   *
   * Then using the client certificate public key we should be able to verify that
   * the client secret has been signed by Moonlight
   */
  void clientpairingsecret(pair_session_t &sess, boost::property_tree::ptree &tree, const std::string &client_pairing_secret);

  nlohmann::json pending_pin();
  bool pin(std::string pin, std::string name, std::string_view request_id);

  /**
   * @brief Remove single client.
   * @param uuid The UUID of the client to remove.
   * @examples
   * nvhttp::unpair_client("4D7BB2DD-5704-A405-B41C-891A022932E1");
   * @examples_end
   */
  bool unpair_client(std::string_view uuid);

  /**
   * @brief Get all paired clients.
   * @return The list of all paired clients.
   * @examples
   * nlohmann::json clients = nvhttp::get_all_clients();
   * @examples_end
   */
  nlohmann::json get_all_clients();

  /**
   * @brief Remove all paired clients.
   * @return Whether the change was saved successfully.
   * @examples
   * nvhttp::erase_all_clients();
   * @examples_end
   */
  bool erase_all_clients();

  /**
   * @brief Get codec mode flags.
   *
   * @return Moonlight codec capability bitmask for the currently probed encoders.
   */
  uint32_t get_codec_mode_flags();

  /**
   * @brief      Stops a session.
   *
   * @param      session   The session
   * @param[in]  graceful  Whether to stop gracefully
   */
  void stop_session(stream::session_t& session, bool graceful);

  /**
   * @brief      Finds and stop session.
   *
   * @param[in]  uuid      The uuid string
   * @param[in]  graceful  Whether to stop gracefully
   */
  bool find_and_stop_session(const std::string& uuid, bool graceful);

  /**
   * @brief      Update device info
   *
   * @param[in]  uuid       The uuid string
   * @param[in]  name       New name
   * @param[in]  do_cmds    The do commands
   * @param[in]  undo_cmds  The undo commands
   * @param[in]  newPerm    New permission
   * @param[in]  enable_legacy_ordering  Enable legacy ordering
   * @param[in]  allow_client_commands  Allow client commands
   * @param[in]  always_use_virtual_display  Always use virtual display
   * 
   * @return     Whether the update is successful
   */
  bool update_device_info(
    const std::string& uuid,
    const std::string& name,
    const std::string& display_mode,
    const cmd_list_t& do_cmds,
    const cmd_list_t& undo_cmds,
    const crypto::PERM newPerm,
    const bool enable_legacy_ordering,
    const bool allow_client_commands,
    const bool always_use_virtual_display,
    const bool confirm_full_access,
    const int dpi_scale = -1,
    const double mouse_sensitivity = 0.0
  );
}  // namespace nvhttp
