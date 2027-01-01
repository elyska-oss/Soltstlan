/**
 * @file src/logging.h
 * @brief Declarations for logging related functions.
 */
#pragma once

// standard includes
#include <cstddef>
#include <filesystem>
#include <format>
#include <new>
#include <string>
#include <system_error>

// lib includes
#include <boost/log/common.hpp>
#include <boost/log/sinks.hpp>

using text_sink = boost::log::sinks::asynchronous_sink<boost::log::sinks::text_ostream_backend>;

extern boost::log::sources::severity_logger<int> verbose;
extern boost::log::sources::severity_logger<int> debug;
extern boost::log::sources::severity_logger<int> info;
extern boost::log::sources::severity_logger<int> warning;
extern boost::log::sources::severity_logger<int> error;
extern boost::log::sources::severity_logger<int> fatal;
#ifdef SUNSHINE_TESTS
extern boost::log::sources::severity_logger<int> tests;
#endif

#include "config.h"
#include "stat_trackers.h"

/**
 * @brief Handles the initialization and deinitialization of the logging system.
 */
namespace logging {
  /**
   * @brief The number of previous log files retained during rotation.
   */
  inline constexpr std::size_t retained_log_file_count {5};

#ifdef _WIN32
  namespace detail {
    /**
     * @brief Check whether a path exists as a Windows reparse point (symlink, junction, or mount point).
     *
     * @param path Path to inspect without following reparse points.
     * @param ec Cleared on success or missing path; set on query failure.
     * @return True if the path exists and has FILE_ATTRIBUTE_REPARSE_POINT set.
     */
    bool is_windows_reparse_point(const std::filesystem::path &path, std::error_code &ec) noexcept;
  }  // namespace detail
#endif

  /**
   * @brief Rotate a log file while retaining up to five previous logs.
   *
   * The current log is renamed with a `.1` suffix, existing rotated logs are
   * advanced by one generation, and the previous `.5` log is removed.
   * Refuses to follow or mutate symlinks, Windows reparse points, or non-regular files.
   *
   * @param log_file Path to the current log file.
   * @return An error code when rotation fails, or a clear error code on success.
   */
  inline std::error_code rotate_log_file(const std::filesystem::path &log_file) noexcept {
    if (log_file.empty()) {
      return std::make_error_code(std::errc::invalid_argument);
    }

    const auto rotated_log_path = [&log_file](std::size_t generation) {
      auto rotated_path = log_file;
      rotated_path += std::format(".{}", generation);
      return rotated_path;
    };

    const auto validate_entry = [](const std::filesystem::path &path, bool expect_directory) noexcept -> std::error_code {
#ifdef _WIN32
      std::error_code reparse_error;
      if (detail::is_windows_reparse_point(path, reparse_error)) {
        return std::make_error_code(std::errc::operation_not_permitted);
      }
      if (reparse_error) {
        return reparse_error;
      }
#endif
      std::error_code status_error;
      const auto status = std::filesystem::symlink_status(path, status_error);
      if (status.type() == std::filesystem::file_type::not_found) {
        return {};
      }
      if (status_error) {
        return status_error;
      }
      if (status.type() == std::filesystem::file_type::symlink) {
        return std::make_error_code(std::errc::operation_not_permitted);
      }
      if (expect_directory) {
        if (status.type() != std::filesystem::file_type::directory) {
          return std::make_error_code(std::errc::not_a_directory);
        }
      } else if (status.type() != std::filesystem::file_type::regular) {
        return std::make_error_code(std::errc::operation_not_permitted);
      }
      return {};
    };

    try {
      if (log_file.has_parent_path()) {
        if (const auto parent_error = validate_entry(log_file.parent_path(), true)) {
          return parent_error;
        }
      }

      // Pre-validate the current log and every rotated slot before deleting or renaming anything.
      if (const auto current_error = validate_entry(log_file, false)) {
        return current_error;
      }
      for (std::size_t generation = 1; generation <= retained_log_file_count; ++generation) {
        if (const auto slot_error = validate_entry(rotated_log_path(generation), false)) {
          return slot_error;
        }
      }

      const auto oldest_path = rotated_log_path(retained_log_file_count);
      std::error_code ec;
      const auto oldest_status = std::filesystem::symlink_status(oldest_path, ec);
      if (oldest_status.type() != std::filesystem::file_type::not_found) {
        if (ec) {
          return ec;
        }
        if (oldest_status.type() != std::filesystem::file_type::regular) {
          return std::make_error_code(std::errc::operation_not_permitted);
        }
        std::filesystem::remove(oldest_path, ec);
        if (ec) {
          return ec;
        }
      }

      for (auto generation = retained_log_file_count; generation > 1; --generation) {
        const auto previous_path = rotated_log_path(generation - 1);
        ec.clear();
        const auto previous_status = std::filesystem::symlink_status(previous_path, ec);
        if (previous_status.type() == std::filesystem::file_type::not_found) {
          continue;
        }
        if (ec) {
          return ec;
        }
        if (previous_status.type() != std::filesystem::file_type::regular) {
          return std::make_error_code(std::errc::operation_not_permitted);
        }
        std::filesystem::rename(previous_path, rotated_log_path(generation), ec);
        if (ec) {
          return ec;
        }
      }

      ec.clear();
      const auto current_status = std::filesystem::symlink_status(log_file, ec);
      if (current_status.type() != std::filesystem::file_type::not_found) {
        if (ec) {
          return ec;
        }
        if (current_status.type() != std::filesystem::file_type::regular) {
          return std::make_error_code(std::errc::operation_not_permitted);
        }
        std::filesystem::rename(log_file, rotated_log_path(1), ec);
        if (ec) {
          return ec;
        }
      }

      return {};
    } catch (const std::filesystem::filesystem_error &filesystem_error) {
      return filesystem_error.code();
    } catch (const std::bad_alloc &) {
      return std::make_error_code(std::errc::not_enough_memory);
    }
  }

  class deinit_t {
  public:
    /**
     * @brief A destructor that restores the initial state.
     */
    ~deinit_t();
  };

  /**
   * @brief Deinitialize the logging system.
   * @examples
   * deinit();
   * @examples_end
   */
  void deinit();

  void formatter(const boost::log::record_view &view, boost::log::formatting_ostream &os);

  /**
   * @brief Rotate the current log file and initialize the logging system.
   * @param min_log_level The minimum log level to output.
   * @param log_file The log file to write to.
   * @return An object that will deinitialize the logging system when it goes out of scope.
   * @examples
   * log_init(2, "sunshine.log");
   * @examples_end
   */
  [[nodiscard]] std::unique_ptr<deinit_t> init(int min_log_level, const std::string &log_file);

  /**
   * @brief Setup AV logging.
   * @param min_log_level The log level.
   */
  void setup_av_logging(int min_log_level);

  /**
   * @brief Setup logging for libdisplaydevice.
   * @param min_log_level The log level.
   */
  void setup_libdisplaydevice_logging(int min_log_level);

  /**
   * @brief Flush the log.
   * @examples
   * log_flush();
   * @examples_end
   */
  void log_flush();

  /**
   * @brief Print help to stdout.
   * @param name The name of the program.
   * @examples
   * print_help("sunshine");
   * @examples_end
   */
  void print_help(const char *name);

  /**
   * @brief A helper class for tracking and logging numerical values across a period of time
   * @examples
   * min_max_avg_periodic_logger<int> logger(debug, "Test time value", "ms", 5s);
   * logger.collect_and_log(1);
   * // ...
   * logger.collect_and_log(2);
   * // after 5 seconds
   * logger.collect_and_log(3);
   * // In the log:
   * // [2024:01:01:12:00:00]: Debug: Test time value (min/max/avg): 1ms/3ms/2.00ms
   * @examples_end
   */
  template<typename T>
  class min_max_avg_periodic_logger {
  public:
    min_max_avg_periodic_logger(boost::log::sources::severity_logger<int> &severity, std::string_view message, std::string_view units, std::chrono::seconds interval_in_seconds = std::chrono::seconds(20)):
        severity(severity),
        message(message),
        units(units),
        interval(interval_in_seconds),
        enabled(config::sunshine.min_log_level <= severity.default_severity()) {
    }

    void collect_and_log(const T &value) {
      if (enabled) {
        auto print_info = [&](const T &min_value, const T &max_value, double avg_value) {
          auto f = stat_trackers::two_digits_after_decimal();
          if constexpr (std::is_floating_point_v<T>) {
            BOOST_LOG(severity.get()) << message << " (min/max/avg): " << f % min_value << units << "/" << f % max_value << units << "/" << f % avg_value << units;
          } else {
            BOOST_LOG(severity.get()) << message << " (min/max/avg): " << min_value << units << "/" << max_value << units << "/" << f % avg_value << units;
          }
        };
        tracker.collect_and_callback_on_interval(value, print_info, interval);
      }
    }

    void collect_and_log(std::function<T()> func) {
      if (enabled) {
        collect_and_log(func());
      }
    }

    void reset() {
      if (enabled) {
        tracker.reset();
      }
    }

    bool is_enabled() const {
      return enabled;
    }

  private:
    std::reference_wrapper<boost::log::sources::severity_logger<int>> severity;
    std::string message;
    std::string units;
    std::chrono::seconds interval;
    bool enabled;
    stat_trackers::min_max_avg_tracker<T> tracker;
  };

  /**
   * @brief A helper class for tracking and logging short time intervals across a period of time
   * @examples
   * time_delta_periodic_logger logger(debug, "Test duration", 5s);
   * logger.first_point_now();
   * // ...
   * logger.second_point_now_and_log();
   * // after 5 seconds
   * logger.first_point_now();
   * // ...
   * logger.second_point_now_and_log();
   * // In the log:
   * // [2024:01:01:12:00:00]: Debug: Test duration (min/max/avg): 1.23ms/3.21ms/2.31ms
   * @examples_end
   */
  class time_delta_periodic_logger {
  public:
    time_delta_periodic_logger(boost::log::sources::severity_logger<int> &severity, std::string_view message, std::chrono::seconds interval_in_seconds = std::chrono::seconds(20)):
        logger(severity, message, "ms", interval_in_seconds) {
    }

    void first_point(const std::chrono::steady_clock::time_point &point) {
      if (logger.is_enabled()) {
        point1 = point;
      }
    }

    void first_point_now() {
      if (logger.is_enabled()) {
        first_point(std::chrono::steady_clock::now());
      }
    }

    void second_point_and_log(const std::chrono::steady_clock::time_point &point) {
      if (logger.is_enabled()) {
        logger.collect_and_log(std::chrono::duration<double, std::milli>(point - point1).count());
      }
    }

    void second_point_now_and_log() {
      if (logger.is_enabled()) {
        second_point_and_log(std::chrono::steady_clock::now());
      }
    }

    void reset() {
      if (logger.is_enabled()) {
        logger.reset();
      }
    }

    bool is_enabled() const {
      return logger.is_enabled();
    }

  private:
    std::chrono::steady_clock::time_point point1 = std::chrono::steady_clock::now();
    min_max_avg_periodic_logger<double> logger;
  };

  /**
   * @brief Enclose string in square brackets.
   * @param input Input string.
   * @return Enclosed string.
   */
  std::string bracket(const std::string &input);

  /**
   * @brief Enclose string in square brackets.
   * @param input Input string.
   * @return Enclosed string.
   */
  std::wstring bracket(const std::wstring &input);

}  // namespace logging
