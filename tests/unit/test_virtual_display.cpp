#include <gtest/gtest.h>

#include <src/platform/windows/video_status.h>
#include <src/platform/windows/virtual_display_policy.h>

namespace {
  using namespace VDISPLAY;
  using namespace std::chrono_literals;

  TEST(VirtualDisplay, AutomaticSelectionSkipsConsoleAndSoftwareAdapters) {
    EXPECT_EQ(adapterPriority(L"Basic Display", 0x1414, false, {}, {}), 0);
    EXPECT_EQ(adapterPriority(L"VM console", 0x1af4, false, {}, {}), 0);
    EXPECT_EQ(adapterPriority(L"Software", 0x8086, true, {}, {}), 0);
    EXPECT_GT(adapterPriority(L"Intel VF", 0x8086, false, {}, {}), 0);
    EXPECT_GT(adapterPriority(L"NVIDIA", 0x10de, false, {}, {}), 0);
    EXPECT_GT(adapterPriority(L"AMD", 0x1002, false, {}, {}), 0);
  }

  TEST(VirtualDisplay, ExplicitAdapterWinsOverEncoderPreference) {
    EXPECT_GT(adapterPriority(L"Intel VF", 0x8086, false, L"Intel VF", "nvenc"), 0);
    EXPECT_EQ(adapterPriority(L"NVIDIA", 0x10de, false, L"Intel VF", "nvenc"), 0);
    EXPECT_EQ(adapterPriority(L"Intel VF", 0x8086, false, L"Missing", {}), 0);
    EXPECT_GT(adapterPriority(L"Intel VF", 0x8086, false, {}, "quicksync"),
              adapterPriority(L"NVIDIA", 0x10de, false, {}, "quicksync"));
    EXPECT_GT(adapterPriority(L"AMD", 0x1002, false, {}, "amdvce"),
              adapterPriority(L"Intel VF", 0x8086, false, {}, "amdvce"));
    EXPECT_GT(adapterPriority(L"NVIDIA", 0x10de, false, {}, "nvenc"),
              adapterPriority(L"AMD", 0x1002, false, {}, "nvenc"));
  }

  TEST(VirtualDisplay, TargetIdIsScopedToTheAdapter) {
    struct luid_t {
      int HighPart, LowPart;
    };
    struct target_t {
      int id;
      luid_t adapterId;
    };
    struct {
      int TargetId;
      luid_t AdapterLuid;
    } added {1, {2, 3}};

    EXPECT_TRUE(matchesTarget(target_t {1, {2, 3}}, added));
    EXPECT_FALSE(matchesTarget(target_t {1, {0, 3}}, added));
    EXPECT_FALSE(matchesTarget(target_t {1, {2, 0}}, added));
    EXPECT_FALSE(matchesTarget(target_t {0, {2, 3}}, added));
  }

  TEST(VirtualDisplay, NeverAdoptsOrRemovesAConflictingMonitor) {
    int attempts = 0;
    int removals = 0;
    const auto attempt = [&] { ++attempts; return false; };
    const auto rollback = [&] { ++removals; };
    EXPECT_FALSE(addWithRollback([] { return false; }, attempt, rollback));
    EXPECT_EQ(attempts, 0);
    int checks = 0;
    EXPECT_FALSE(addWithRollback([&] { return ++checks == 1; }, attempt, rollback));
    EXPECT_EQ(attempts, 1);
    EXPECT_EQ(removals, 0);
    EXPECT_TRUE(addWithRollback([] { return true; }, [] { return true; }, rollback));
    EXPECT_EQ(removals, 0);
    EXPECT_FALSE(addWithRollback([] { return true; }, attempt, rollback));
    EXPECT_EQ(removals, 1);
  }

  TEST(EncoderMeter, UsesNearestRankAndActualOutputIntervals) {
    const std::chrono::steady_clock::time_point origin {};
    encoder_meter_t meter;
    meter.submit(1, origin);
    meter.complete(1, origin);
    for (int i = 1; i <= 20; ++i) {
      ASSERT_FALSE(meter.ready);
      const auto out = origin + i * 50ms;
      meter.submit(i + 1, out - i * 1ms);
      meter.complete(i + 1, out);
    }
    ASSERT_TRUE(meter.ready);
    EXPECT_EQ(meter.ready->samples, 20u);
    EXPECT_DOUBLE_EQ(meter.ready->latency_p95_ms, 19.);
    EXPECT_DOUBLE_EQ(meter.ready->fps, 20.);
  }

  TEST(EncoderMeter, MatchesReorderedOutputAndIgnoresDuplicatePackets) {
    const std::chrono::steady_clock::time_point origin {};
    encoder_meter_t meter;
    meter.submit(1, origin);
    meter.complete(1, origin);
    meter.submit(2, origin + 10ms);
    meter.submit(3, origin + 20ms);
    meter.complete(3, origin + 30ms);
    meter.complete(3, origin + 40ms);
    meter.complete(2, origin + 1s);
    ASSERT_TRUE(meter.ready);
    EXPECT_EQ(meter.ready->samples, 2u);
    EXPECT_DOUBLE_EQ(meter.ready->latency_p95_ms, 990.);
    EXPECT_DOUBLE_EQ(meter.ready->fps, 2.);
  }

  TEST(EncoderMeter, RejectsUnmatchedTimestampsAndBoundsStorage) {
    const std::chrono::steady_clock::time_point origin {};
    encoder_meter_t meter;
    meter.submit(1, origin);
    meter.complete(1, origin);
    meter.submit(2, origin);
    meter.submit(130, origin);
    meter.complete(2, origin + 1s);
    meter.complete(-1, origin + 2s);
    EXPECT_FALSE(meter.ready);
    for (int i = 0; i <= 2000; ++i) {
      const auto out = origin + 3s + i * 500us;
      meter.submit(131 + i, out - 1ms);
      meter.complete(131 + i, out);
    }
    ASSERT_TRUE(meter.ready);
    EXPECT_EQ(meter.ready->samples, 1024u);
    EXPECT_DOUBLE_EQ(meter.ready->latency_p95_ms, 1.);
    EXPECT_DOUBLE_EQ(meter.ready->fps, 2000.);
  }

  TEST(EncoderMeter, ResultsExpireAndNeverCrossSessions) {
    const std::chrono::steady_clock::time_point now {};
    video_status_store_t store;
    auto first = store.begin_stream({"Intel VF", "DISPLAY2", "quicksync", "h264_qsv"});
    store.publish(first, {4.5, 60., 60, now});
    EXPECT_TRUE(store.read(now).stream.window);
    auto second = store.begin_stream({"Intel VF", "DISPLAY2", "quicksync", "hevc_qsv"});
    EXPECT_FALSE(store.read(now).stream.window);
    store.end_stream(second);
    EXPECT_TRUE(store.read(now + 1s).stream.window);
    EXPECT_FALSE(store.read(now + 3s).stream.window);
    store.end_stream(first);
    EXPECT_FALSE(store.read(now).stream.window);
  }

  TEST(VirtualDisplay, DiagnoseGpuMismatchOnlyOnTheLiveVirtualOutput) {
    video_status_store_t store;
    store.update([](auto &s) {
      s.render_gpu = "Intel VF";
      s.virtual_display = "DISPLAY2";
    });
    auto stream = store.begin_stream({"AMD", "DISPLAY2", "amdvce", "h264_amf"});
    EXPECT_EQ(store.read().diagnostic, "gpu_mismatch");
    store.end_stream(stream);
    EXPECT_TRUE(store.read().diagnostic.empty());
    stream = store.begin_stream({"AMD", "DISPLAY1", "amdvce", "h264_amf"});
    EXPECT_TRUE(store.read().diagnostic.empty());
    store.end_stream(stream);
  }

  TEST(VirtualDisplay, OnlyLiveSessionsReportActiveCaptureAndCodec) {
    video_status_store_t store;
    store.update([](auto &s) { s.probe_encoder = "quicksync"; });
    EXPECT_TRUE(store.read().stream.encoder.empty());
    const auto first = store.begin_stream({"Intel VF", "DISPLAY2", "quicksync", "h264_qsv"});
    const auto second = store.begin_stream({"Intel VF", "DISPLAY2", "quicksync", "hevc_qsv"});
    EXPECT_EQ(store.read().stream.codec, "hevc_qsv");
    store.end_stream(second);
    EXPECT_EQ(store.read().stream.codec, "h264_qsv");
    store.end_stream(first);
    const auto idle = store.read();
    EXPECT_EQ(idle.probe_encoder, "quicksync");
    EXPECT_TRUE(idle.stream.encoder.empty());
    EXPECT_TRUE(idle.stream.display.empty());
    EXPECT_TRUE(idle.stream.gpu.empty());
  }
}  // namespace
