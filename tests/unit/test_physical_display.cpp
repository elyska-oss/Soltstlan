/**
 * @file tests/unit/test_physical_display.cpp
 * @brief Hardware-independent recovery and streaming policy tests.
 */
#include <gtest/gtest.h>
#include <src/physical_display_policy.h>

namespace {
  using namespace std::chrono_literals;
  using namespace physical_display;

  constexpr Mode television {3840, 2160, 119880};
  constexpr Mode desktop {1920, 1080, 60000};
  constexpr Request client {desktop, desktop, false};
  const Profile example {"tv", "dummy", "Ctrl+Alt+Shift+T", false, false, television, true};

  struct FakePort {
    Time clock {};
    std::vector<Device> devices {
      {.id = "tv", .display = "GDI-1", .active = true, .primary = true, .mode = television, .hdr = true},
      {.id = "dummy", .mode = desktop, .hdr = false}
    };
    std::vector<std::string> applied;
    Profile saved;
    std::optional<Profile> journal;
    bool writable {true}, valid {true}, busy {};
    std::string failure;

    Time now() const {
      return clock;
    }

    const auto &enumerate() const {
      return devices;
    }

    bool claim() const {
      return !busy;
    }

    bool apply_plug(const std::string &id, const Mode &mode, bool hdr) {
      return apply(id, mode, hdr);
    }

    bool apply(const std::string &id, const Mode &mode, std::optional<bool> hdr) {
      applied.push_back(id);
      if (failure == id || !find_unique(devices, id)) return false;
      for (auto &d : devices) {
        d.primary = d.active = d.id == id;
        // Windows can reuse a GDI name for the newly enabled output.
        d.display = d.active ? "GDI-1" : "";
        if (d.active) {
          d.mode = physical_outputs::detail::resolve(mode, d.mode);
          if (hdr) d.hdr = hdr;
        }
      }
      return true;
    }

    bool verified(const std::string &id, const std::string &display) const {
      const auto *d = find_unique(devices, id);
      return valid && only(devices, d) && d->display == display;
    }

    bool save(const Profile &profile, const std::optional<Profile> &candidate) {
      if (!writable) return false;
      saved = profile;
      journal = candidate;
      return true;
    }
  };

  struct PhysicalRouting: testing::Test {
    FakePort port;
    Router<FakePort> router {port};

    void bind() {
      ASSERT_EQ(router.test(example), "");
      ASSERT_EQ(router.confirm(), "");
      ASSERT_EQ(port.saved, example);
      ASSERT_FALSE(port.journal);
      port.applied.clear();
    }
  };

  TEST_F(PhysicalRouting, DoesNothingUntilBoundAndRejectsAmbiguousDevices) {
    router.idle();
    EXPECT_EQ(router.phase(port.devices), "off");
    EXPECT_FALSE(router.managed());
    auto p = example;
    p.tv = p.plug;
    EXPECT_EQ(router.test(p), "invalid");
    p = example;
    p.hotkey = "Ctrl+X";
    EXPECT_EQ(router.test(p), "invalid");
    port.devices.push_back(port.devices.back());
    EXPECT_EQ(router.test(example), "missing");
    port.devices.pop_back();
    port.devices[1].active = true;
    EXPECT_EQ(router.test(example), "initial_tv_only");
    EXPECT_TRUE(port.applied.empty());
  }

  TEST_F(PhysicalRouting, PreviewJournalsBeforeSwitchAndExpiresWithoutCommit) {
    port.busy = true;
    EXPECT_EQ(router.test(example), "busy");
    EXPECT_FALSE(port.journal);
    port.busy = false;
    port.writable = false;
    EXPECT_EQ(router.test(example), "save_failed");
    EXPECT_TRUE(port.applied.empty());
    port.writable = true;
    ASSERT_EQ(router.test(example), "");
    EXPECT_EQ(router.phase(port.devices), "preview");
    ASSERT_TRUE(port.journal);
    EXPECT_FALSE(port.saved.enabled());
    EXPECT_EQ(router.start(client, false), "locked");
    EXPECT_EQ(router.test(example), "busy");
    EXPECT_EQ(router.disable(), "busy");
    port.clock += 15s;
    EXPECT_EQ(router.confirm(), "no_preview");
    EXPECT_FALSE(router.managed());
    EXPECT_FALSE(port.journal);
    EXPECT_TRUE(only(port.devices, &port.devices.front()));
  }

  TEST_F(PhysicalRouting, FailedRecoveryCanBeExplicitlyAbandoned) {
    port.failure = "tv";
    EXPECT_EQ(router.test(example), "apply_failed");
    EXPECT_TRUE(router.blocked());
    port.writable = false;
    EXPECT_EQ(router.disable(), "save_failed");
    EXPECT_TRUE(router.blocked());
    port.writable = true;
    EXPECT_EQ(router.disable(), "");
    EXPECT_FALSE(port.journal);
    EXPECT_FALSE(router.managed());
    EXPECT_EQ(router.confirm(), "no_preview");
  }

  TEST_F(PhysicalRouting, PartiallyRestoredTvIsRetriedAndNeverLearned) {
    bind();
    ASSERT_EQ(router.start(client, false), "");
    ASSERT_TRUE(port.apply("tv", desktop, false));
    port.failure = "tv";
    router.finish();
    EXPECT_EQ(router.issue, "apply_failed");
    ASSERT_EQ(router.start(client, false), "");
    EXPECT_EQ(router.profile.local, television);
    port.failure.clear();
    ASSERT_TRUE(port.apply("tv", desktop, false));
    port.failure = "tv";
    router.finish();
    port.failure.clear();
    router.idle();
    EXPECT_TRUE(router.issue.empty());
    EXPECT_EQ(port.devices.front().mode, television);
    EXPECT_EQ(port.devices.front().hdr, true);
  }

  TEST_F(PhysicalRouting, FailedRollbackNeverAuthorizesConfirmation) {
    port.failure = "tv";
    EXPECT_EQ(router.test(example), "apply_failed");
    EXPECT_TRUE(router.blocked());
    EXPECT_TRUE(port.journal);
    port.failure.clear();
    EXPECT_EQ(router.confirm(), "no_preview");
    port.clock += 5s;
    router.idle();
    EXPECT_FALSE(router.managed());
    EXPECT_FALSE(port.journal);
    EXPECT_TRUE(only(port.devices, &port.devices.front()));
  }

  TEST_F(PhysicalRouting, CrashDuringPreviewRecoversOnlyCommittedProfile) {
    ASSERT_EQ(router.test(example), "");
    ASSERT_TRUE(port.apply("dummy", desktop, false));
    Router<FakePort> restart {port};
    restart.profile = port.saved;
    restart.preview = port.journal;
    restart.idle();
    EXPECT_FALSE(restart.managed());
    EXPECT_FALSE(port.journal);
    EXPECT_EQ(port.devices.front().mode, television);
    EXPECT_EQ(port.devices.front().hdr, true);
  }

  TEST_F(PhysicalRouting, HasSeparateLocalAndStreamingPreferences) {
    bind();
    const Mode changed {2560, 1440, 60000};
    port.devices.front().mode = changed;
    port.devices.front().hdr = false;
    ASSERT_EQ(router.start(client, false), "");
    EXPECT_EQ(port.saved.local, changed);
    EXPECT_EQ(port.saved.local_hdr, false);
    EXPECT_TRUE(port.verified("dummy", router.capture));
    EXPECT_FALSE(port.verified("tv", router.capture));
    EXPECT_EQ(router.disable(), "busy");
    router.finish();
    EXPECT_TRUE(router.capture.empty());
    EXPECT_EQ(port.devices.front().mode, changed);
    EXPECT_EQ(port.devices.front().hdr, false);
    EXPECT_EQ(router.phase(port.devices), "tv");
    EXPECT_EQ(router.disable(), "");
    EXPECT_FALSE(router.managed());
  }

  TEST_F(PhysicalRouting, NoCaptureWhenMissingUnsupportedOrRebound) {
    bind();
    auto hdr = client;
    hdr.hdr = true;
    EXPECT_EQ(router.start(hdr, false), "hdr_unsupported");
    port.devices[1].id = "replacement";
    EXPECT_EQ(router.start(client, false), "missing");
    EXPECT_TRUE(port.applied.empty());
    port.devices[1].id = "dummy";
    port.failure = "dummy";
    EXPECT_EQ(router.start(client, false), "unsupported");
    EXPECT_TRUE(router.capture.empty());
    port.failure.clear();
    port.valid = false;
    EXPECT_EQ(router.start(client, false), "apply_failed");
    EXPECT_TRUE(router.capture.empty());
    EXPECT_TRUE(only(port.devices, &port.devices.front()));
  }

  TEST_F(PhysicalRouting, TvHotplugCannotStealStreamOrOverwriteLocalSettings) {
    bind();
    const auto tv = port.devices.front();
    port.devices.erase(port.devices.begin());
    router.idle();
    EXPECT_EQ(router.phase(port.devices), "standby");
    ASSERT_EQ(router.start(client, false), "");
    auto reconnected = tv;
    reconnected.active = false;
    port.devices.push_back(reconnected);
    router.idle();
    EXPECT_TRUE(port.verified("dummy", router.capture));
    EXPECT_EQ(router.profile.local, television);
    port.devices.pop_back();
    router.finish();
    EXPECT_EQ(router.phase(port.devices), "standby");
    port.devices.push_back(reconnected);
    router.idle();
    EXPECT_EQ(router.phase(port.devices), "tv");
    EXPECT_EQ(port.devices.back().hdr, true);
  }

  TEST_F(PhysicalRouting, RejectsUnrestorableTvBeforeTouchingTheDesktop) {
    port.devices.front().restorable = false;
    EXPECT_EQ(router.test(example), "tv_mode");
    EXPECT_TRUE(port.applied.empty());
    EXPECT_FALSE(port.journal);
    port.devices.front().restorable = true;
    bind();
    port.devices.front().restorable = false;
    EXPECT_EQ(router.start(client, false), "tv_mode");
    EXPECT_TRUE(port.applied.empty());
    EXPECT_TRUE(router.capture.empty());
  }

  TEST_F(PhysicalRouting, ReturningTvStillNeedsRestorationWhenWindowsAlreadySelectedIt) {
    bind();
    ASSERT_TRUE(router.can_skip_idle());
    const auto tv = port.devices.front();
    port.devices.erase(port.devices.begin());
    router.idle();
    port.devices.push_back(tv);
    ASSERT_TRUE(port.apply("tv", desktop, false));
    EXPECT_EQ(router.phase(port.enumerate()), "tv");
    ASSERT_FALSE(router.can_skip_idle());
    router.idle();
    EXPECT_EQ(port.devices.back().mode, television);
    EXPECT_EQ(port.devices.back().hdr, true);
    EXPECT_TRUE(router.can_skip_idle());
  }

  TEST_F(PhysicalRouting, SameModeSharingAndResumeNeverReapplyUnderViewers) {
    bind();
    ASSERT_EQ(router.start(client, false), "");
    const auto before = router.generation;
    auto conflict = client;
    conflict.desktop.millihertz = 120000;
    EXPECT_EQ(router.start(conflict, true), "busy");
    EXPECT_EQ(router.start(client, true), "");
    EXPECT_EQ(router.generation, before);
    router.disconnect();
    EXPECT_EQ(router.phase(port.devices), "reconnecting");
    port.clock += 14s;
    ASSERT_EQ(router.start(client, false), "");
    EXPECT_FALSE(router.reconnecting);
    EXPECT_GT(router.generation, before);
    EXPECT_EQ(port.applied, (std::vector<std::string> {"dummy"}));
    EXPECT_EQ(router.phase(port.devices), "streaming");
  }

  TEST_F(PhysicalRouting, RecoveryLockSurvivesRestartAndTvLoss) {
    bind();
    ASSERT_EQ(router.start(client, false), "");
    router.disconnect();
    auto deadline = router.deadline;
    port.clock += 4s;
    router.disconnect();
    EXPECT_EQ(deadline, router.deadline);
    port.devices.erase(port.devices.begin());
    EXPECT_EQ(router.lock(true), "");
    EXPECT_TRUE(router.capture.empty());
    Router<FakePort> restart {port};
    restart.profile = port.saved;
    EXPECT_TRUE(restart.blocked());
    EXPECT_EQ(restart.start(client, false), "locked");
    EXPECT_EQ(restart.lock(false), "");
    EXPECT_EQ(restart.start(client, false), "");
    port.devices.clear();
    restart.finish();
    EXPECT_EQ(restart.phase(port.devices), "waiting");
    EXPECT_TRUE(restart.capture.empty());
  }

  TEST_F(PhysicalRouting, TenThousandSimulatedTransitions) {
    bind();
    for (int i = 0; i < 10000; ++i) {
      ASSERT_EQ(router.start(client, false), "");
      ASSERT_TRUE(port.verified("dummy", router.capture));
      router.disconnect();
      if ((i % 3) == 0) {
        port.clock += 10s;
        ASSERT_EQ(router.start(client, false), "");
      }
      if ((i % 7) == 0) {
        ASSERT_EQ(router.lock(true), "");
        ASSERT_EQ(router.start(client, false), "locked");
        ASSERT_EQ(router.lock(false), "");
      } else {
        router.finish();
      }
      ASSERT_TRUE(router.capture.empty());
      ASSERT_TRUE(only(port.devices, &port.devices[0]));
      ASSERT_EQ(port.devices[0].mode, television);
      ASSERT_EQ(port.devices[0].hdr, true);
    }
  }
}  // namespace
