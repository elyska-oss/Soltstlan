/**
 * @file tests/unit/test_virtual_display_installer.cpp
 * @brief Offline tests of Windows VDA ownership and recovery decisions.
 */
#include <gtest/gtest.h>
#include <tools/virtual_display_state.h>

namespace {
  using namespace vda;
  const receipt owned {{L"oem6.inf", {expected_inf, true}}};
  const inventory running {instance, L"oem6.inf", expected_inf, false, true, true};

  TEST(VdaInstaller, PreservesExistingDriverStoreOwnership) {
    auto staged = owned;
    staged.emplace(L"oem78.inf", package {expected_inf, false});
    const auto recovered = parse_receipt(serialize(staged));
    ASSERT_EQ(recovered.size(), 2u);
    EXPECT_TRUE(recovered.at(L"oem6.inf").owned);
    EXPECT_FALSE(recovered.at(L"oem78.inf").owned);
    EXPECT_EQ(recovered.at(L"oem78.inf").digest, expected_inf);
    EXPECT_EQ(serialize(recovered), serialize(staged));
  }

  TEST(VdaInstaller, RejectsUnrecognizedOrPartialReceipts) {
    const auto encoded = serialize(owned);
    EXPECT_THROW(parse_receipt(L""), std::runtime_error);
    EXPECT_THROW(parse_receipt(serialize({})), std::runtime_error);
    EXPECT_THROW(parse_receipt(encoded.substr(0, encoded.size() - 1)), std::runtime_error);
    EXPECT_THROW(parse_receipt(encoded + encoded.substr(encoded.find(L'\n'))), std::runtime_error);
    EXPECT_THROW(parse_receipt(encoded + L"\n+oem7.inf|" + std::wstring(64, L'f')), std::runtime_error);
    EXPECT_THROW(parse_receipt(L"v1|ROOT\\OTHER\\0000" + encoded.substr(encoded.find(L'\n'))), std::runtime_error);
  }

  TEST(VdaInstaller, NeverUsesForeignPathsForPackageRemoval) {
    for (const auto *name : {L"oem.inf", L"oem-1.inf", L"oem1.inf.cat", L"..\\oem6.inf", L"C:\\oem6.inf", L"oem1/2.inf", L"oem*.inf"}) {
      EXPECT_FALSE(oem_name(name));
      EXPECT_THROW(parse_receipt(serialize({{name, {expected_inf, true}}})), std::runtime_error);
    }
  }

  TEST(VdaInstaller, RunningDeviceNeedsBothReceiptAndMatchingInstance) {
    EXPECT_EQ(running.classify(owned), state::ready);
    EXPECT_EQ(running.classify({}), state::external);
    auto external = running;
    external.id = L"ROOT\\DEVGEN\\1234";
    EXPECT_EQ(external.classify({}), state::external);
    EXPECT_EQ(external.classify(owned), state::conflict);
    external.running = false;
    EXPECT_EQ(external.classify({}), state::conflict);
  }

  TEST(VdaInstaller, RequiresMatchingPackageNameAndContents) {
    auto altered = running;
    altered.inf = L"oem7.inf";
    EXPECT_EQ(altered.classify(owned), state::conflict);
    altered = running;
    altered.digest = std::wstring(64, L'f');
    EXPECT_EQ(altered.classify(owned), state::conflict);
    EXPECT_EQ(altered.classify({}), state::conflict);
  }

  TEST(VdaInstaller, MissingDeviceOrDriverRequiresRepairOnlyWithReceipt) {
    inventory empty;
    EXPECT_EQ(empty.classify({}), state::absent);
    EXPECT_EQ(empty.classify(owned), state::repair);
    empty.id = instance;
    EXPECT_EQ(empty.classify({}), state::conflict);
    EXPECT_EQ(empty.classify(owned), state::repair);
    auto disabled = running;
    disabled.running = false;
    EXPECT_EQ(disabled.classify(owned), state::repair);
    disabled = running;
    disabled.active_interface = false;
    EXPECT_EQ(disabled.classify(owned), state::repair);
  }

  TEST(VdaInstaller, DuplicateOrForeignInterfaceOverridesAnyReceipt) {
    auto duplicate = running;
    duplicate.conflict = true;
    EXPECT_EQ(duplicate.classify({}), state::conflict);
    EXPECT_EQ(duplicate.classify(owned), state::conflict);
    duplicate.id.clear();
    EXPECT_EQ(duplicate.classify({}), state::conflict);
    EXPECT_EQ(duplicate.classify(owned), state::conflict);
  }

  TEST(VdaInstaller, AllowsMissingMetadataOnlyWhileWaitingForOurBinding) {
    auto device = running;
    device.check_driver(L"", releases[0].version);
    EXPECT_EQ(device.classify(owned, running.inf), state::repair);
    EXPECT_EQ(device.classify(owned), state::conflict);
    EXPECT_EQ(device.classify({}, running.inf), state::conflict);
    EXPECT_EQ(device.classify(owned, L"oem7.inf"), state::conflict);
    device.check_driver(L"Soltstlan", L"");
    EXPECT_EQ(device.classify(owned, running.inf), state::repair);
    device.check_driver(L"Soltstlan", releases[0].version);
    EXPECT_EQ(device.classify(owned, running.inf), state::ready);
  }

  TEST(VdaInstaller, DoesNotRetryAnyExplicitMismatchAsMissingMetadata) {
    auto device = running;
    device.check_driver(L"Other", L"");
    EXPECT_EQ(device.classify(owned, running.inf), state::conflict);
    device = running;
    device.check_driver(L"", L"9.9.9.9");
    EXPECT_EQ(device.classify(owned, running.inf), state::conflict);
    device = running;
    device.id = L"ROOT\\OTHER\\0000";
    device.check_driver(L"", L"");
    EXPECT_EQ(device.classify(owned, running.inf), state::conflict);
    device = running;
    device.digest.clear();
    device.check_driver(L"", L"");
    EXPECT_EQ(device.classify(owned, running.inf), state::conflict);
  }

  TEST(VdaInstaller, DiscardsStaleSnapshotsAndPropagatesFinalError) {
    int waits = 0;
    auto wait = [&]() { ++waits; };
    const auto snapshot = read_inventory([&]() {
      if (!waits) {
        throw device_disappeared("device removed");
      }
      return running;
    }, wait);
    EXPECT_EQ(waits, 1);
    EXPECT_EQ(snapshot.classify(owned), state::ready);
    waits = 0;
    auto stale = []() -> inventory { throw device_disappeared("device removed"); };
    EXPECT_THROW(read_inventory(stale, wait), device_disappeared);
    EXPECT_EQ(waits, 3);
    waits = 0;
    auto denied = []() -> inventory { throw std::runtime_error("access denied"); };
    EXPECT_THROW(read_inventory(denied, wait), std::runtime_error);
    EXPECT_EQ(waits, 0);
  }
}  // namespace
