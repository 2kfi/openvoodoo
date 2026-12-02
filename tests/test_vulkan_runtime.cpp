#include "ov/backend.h"
#include "ov/vulkan_runtime.h"
#include "vulkan_runtime_internal.h"

#include <algorithm>
#include <cstdio>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace {
int failures = 0;

#define CHECK(condition) do { \
  if (!(condition)) { \
    std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; \
  } \
} while (false)

class FakeProvider final : public ov::detail::VulkanProvider {
public:
  ov::VulkanRuntimeStatus loadStatus = ov::VulkanRuntimeStatus::Ok;
  ov::VulkanRuntimeStatus instanceStatus = ov::VulkanRuntimeStatus::Ok;
  ov::VulkanRuntimeStatus enumerationStatus = ov::VulkanRuntimeStatus::Ok;
  std::vector<ov::VulkanDeviceInfo> devices;
  int loadCalls = 0;
  int instanceCalls = 0;
  int enumerationCalls = 0;
  int destroyCalls = 0;
  int unloadCalls = 0;
  bool throwOnEnumeration = false;

  ov::VulkanRuntimeStatus load(std::string &name, ov::VulkanVersion &version,
                              std::string &error) override {
    ++loadCalls;
    name = "test-vulkan-loader";
    version = {1, 3, 0};
    if (loadStatus != ov::VulkanRuntimeStatus::Ok)
      error = "injected loader failure";
    return loadStatus;
  }

  ov::VulkanRuntimeStatus createInstance(const ov::VulkanVersion &, std::string &error) override {
    ++instanceCalls;
    if (instanceStatus != ov::VulkanRuntimeStatus::Ok)
      error = "injected instance failure";
    return instanceStatus;
  }

  ov::VulkanRuntimeStatus enumerateDevices(std::vector<ov::VulkanDeviceInfo> &out,
                                           std::string &error) override {
    ++enumerationCalls;
    if (throwOnEnumeration)
      throw std::bad_alloc();
    if (enumerationStatus != ov::VulkanRuntimeStatus::Ok) {
      error = "injected enumeration failure";
      return enumerationStatus;
    }
    out = devices;
    return ov::VulkanRuntimeStatus::Ok;
  }

  void destroyInstance() noexcept override { ++destroyCalls; }
  void unload() noexcept override { ++unloadCalls; }
};

ov::VulkanDeviceInfo device(std::string name, ov::VulkanDeviceType type,
                            std::uint32_t vendor, std::uint32_t id,
                            bool graphics = true) {
  ov::VulkanDeviceInfo result;
  result.name = std::move(name);
  result.type = type;
  result.vendorId = vendor;
  result.deviceId = id;
  result.apiVersion = {1, 3, 0};
  result.hasGraphicsQueue = graphics;
  result.graphicsQueueFamilyIndex = graphics ? 2u : UINT32_MAX;
  return result;
}

void testSelectionIsDeterministicAndExplained() {
  FakeProvider provider;
  provider.devices = {
      device("Software Vulkan", ov::VulkanDeviceType::Cpu, 1, 2),
      device("Integrated", ov::VulkanDeviceType::IntegratedGpu, 2, 3),
      device("Discrete B", ov::VulkanDeviceType::DiscreteGpu, 3, 2),
      device("Discrete A", ov::VulkanDeviceType::DiscreteGpu, 3, 1),
      device("No graphics", ov::VulkanDeviceType::DiscreteGpu, 4, 1, false)
  };

  const ov::VulkanRuntimeInfo result = ov::detail::discoverVulkan(provider, {});
  CHECK(result.status == ov::VulkanRuntimeStatus::Ok);
  CHECK(result.selectedDeviceIndex.has_value());
  if (result.selectedDeviceIndex) {
    const auto &selected = result.devices[*result.selectedDeviceIndex];
    CHECK(selected.name == "Discrete A");
    CHECK(selected.hasGraphicsQueue);
    CHECK(selected.suitable);
  }
  CHECK(result.rendererAvailable == false);
  CHECK(provider.destroyCalls == 0);
  CHECK(provider.unloadCalls == 0);

  const auto rejected = std::find_if(result.devices.begin(), result.devices.end(),
                                     [](const auto &item) { return item.name == "No graphics"; });
  CHECK(rejected != result.devices.end());
  if (rejected != result.devices.end()) {
    CHECK(!rejected->suitable);
    CHECK(rejected->rejectionReason.find("graphics-capable") != std::string::npos);
  }

  FakeProvider reversed;
  reversed.devices = provider.devices;
  std::reverse(reversed.devices.begin(), reversed.devices.end());
  const auto again = ov::detail::discoverVulkan(reversed, {});
  CHECK(again.selectedDeviceIndex.has_value());
  if (again.selectedDeviceIndex)
    CHECK(again.devices[*again.selectedDeviceIndex].name == "Discrete A");

  FakeProvider duplicateAdapters;
  auto older = device("Same Adapter", ov::VulkanDeviceType::DiscreteGpu, 8, 9);
  older.apiVersion = {1, 1, 0};
  older.graphicsQueueFamilyIndex = 4;
  auto newer = device("Same Adapter", ov::VulkanDeviceType::DiscreteGpu, 8, 9);
  newer.apiVersion = {1, 3, 0};
  newer.graphicsQueueFamilyIndex = 1;
  duplicateAdapters.devices = {older, newer};
  const auto duplicateResult = ov::detail::discoverVulkan(duplicateAdapters, {});
  CHECK(duplicateResult.selectedDeviceIndex.has_value());
  if (duplicateResult.selectedDeviceIndex) {
    const auto &chosen = duplicateResult.devices[*duplicateResult.selectedDeviceIndex];
    CHECK(chosen.apiVersion.minor == 3);
    CHECK(chosen.graphicsQueueFamilyIndex == 1);
  }

  FakeProvider duplicateReversed;
  duplicateReversed.devices = {newer, older};
  const auto duplicateAgain = ov::detail::discoverVulkan(duplicateReversed, {});
  CHECK(duplicateAgain.selectedDeviceIndex.has_value());
  if (duplicateAgain.selectedDeviceIndex) {
    const auto &chosen = duplicateAgain.devices[*duplicateAgain.selectedDeviceIndex];
    CHECK(chosen.apiVersion.minor == 3);
    CHECK(chosen.graphicsQueueFamilyIndex == 1);
  }
}

void testMissingLoaderAndInitializationFailure() {
  FakeProvider missing;
  missing.loadStatus = ov::VulkanRuntimeStatus::LoaderMissing;
  const auto noLoader = ov::detail::discoverVulkan(missing, {});
  CHECK(noLoader.status == ov::VulkanRuntimeStatus::LoaderMissing);
  CHECK(noLoader.error.find("injected") != std::string::npos);
  CHECK(missing.instanceCalls == 0);
  CHECK(missing.unloadCalls == 1);

  FakeProvider badLoader;
  badLoader.loadStatus = ov::VulkanRuntimeStatus::LoaderInitializationFailed;
  const auto loaderFailure = ov::detail::discoverVulkan(badLoader, {});
  CHECK(loaderFailure.status == ov::VulkanRuntimeStatus::LoaderInitializationFailed);
  CHECK(badLoader.unloadCalls == 1);

  FakeProvider incompatible;
  incompatible.instanceStatus = ov::VulkanRuntimeStatus::IncompatibleImplementation;
  const auto instanceFailure = ov::detail::discoverVulkan(incompatible, {});
  CHECK(instanceFailure.status == ov::VulkanRuntimeStatus::IncompatibleImplementation);
  CHECK(incompatible.destroyCalls == 0);
  CHECK(incompatible.unloadCalls == 1);

  FakeProvider oldLoader;
  ov::VulkanRuntimeOptions newerApi;
  newerApi.minimumApiVersion = {1, 4, 0};
  const auto incompatibleLoader = ov::detail::discoverVulkan(oldLoader, newerApi);
  CHECK(incompatibleLoader.status == ov::VulkanRuntimeStatus::IncompatibleImplementation);
  CHECK(oldLoader.instanceCalls == 0);
  CHECK(oldLoader.unloadCalls == 1);
}

void testEnumerationFailureAndPartialCleanup() {
  FakeProvider allocationFailure;
  allocationFailure.throwOnEnumeration = true;
  const auto outOfMemory = ov::detail::discoverVulkan(allocationFailure, {});
  CHECK(outOfMemory.status == ov::VulkanRuntimeStatus::OutOfMemory);
  CHECK(outOfMemory.error.find("Out of memory") != std::string::npos);
  CHECK(allocationFailure.destroyCalls == 1);
  CHECK(allocationFailure.unloadCalls == 1);

  FakeProvider enumerationFailure;
  enumerationFailure.enumerationStatus = ov::VulkanRuntimeStatus::DeviceEnumerationFailed;
  const auto result = ov::detail::discoverVulkan(enumerationFailure, {});
  CHECK(result.status == ov::VulkanRuntimeStatus::DeviceEnumerationFailed);
  CHECK(enumerationFailure.destroyCalls == 1);
  CHECK(enumerationFailure.unloadCalls == 1);

  FakeProvider noDevices;
  const auto empty = ov::detail::discoverVulkan(noDevices, {});
  CHECK(empty.status == ov::VulkanRuntimeStatus::NoPhysicalDevices);
  CHECK(noDevices.destroyCalls == 1);
  CHECK(noDevices.unloadCalls == 1);
}

void testFeatureAndApiRejections() {
  FakeProvider provider;
  auto oldApi = device("Old API", ov::VulkanDeviceType::DiscreteGpu, 1, 1);
  oldApi.apiVersion = {1, 0, 0};
  auto missingFeature = device("No geometry", ov::VulkanDeviceType::IntegratedGpu, 1, 2);
  provider.devices = {oldApi, missingFeature};

  ov::VulkanRuntimeOptions requirements;
  requirements.minimumApiVersion = {1, 1, 0};
  requirements.requireGeometryShader = true;
  const auto result = ov::detail::discoverVulkan(provider, requirements);
  CHECK(result.status == ov::VulkanRuntimeStatus::NoSuitableDevice);
  CHECK(!result.selectedDeviceIndex.has_value());
  CHECK(result.devices.size() == 2);
  CHECK(result.devices[0].rejectionReason.find("below required") != std::string::npos);
  CHECK(result.devices[1].rejectionReason.find("geometryShader") != std::string::npos);
  CHECK(provider.destroyCalls == 1);
  CHECK(provider.unloadCalls == 1);
}

void testSoftwareFallbackRemainsFunctional() {
  ov::BackendKind selected = ov::BackendKind::Vulkan;
  const char *reason = nullptr;
  auto backend = ov::createBestBackend(&selected, &reason);
  CHECK(backend != nullptr);
  CHECK(selected == ov::BackendKind::Software);
  CHECK(reason != nullptr);
  CHECK(backend && backend->kind() == ov::BackendKind::Software);
  CHECK(ov::createBackend(ov::BackendKind::Vulkan) == nullptr);
  if (backend) {
    const ov::BackendDesc desc{8, 8, ov::PixelFormat::ARGB8888};
    CHECK(backend->initialize(desc) == ov::Status::Ok);
    const ov::Color black{0, 0, 0, 255};
    CHECK(backend->clear(black, 1.0f) == ov::Status::Ok);
    CHECK(backend->present() == ov::Status::Ok);
  }
#if !OV_ENABLE_VULKAN
  ov::VulkanRuntime runtime;
  const auto status = runtime.initialize();
  CHECK(status == ov::VulkanRuntimeStatus::Disabled);
  CHECK(!runtime.discoveryAvailable());
  CHECK(!runtime.info().rendererAvailable);
  CHECK(runtime.info().error.find("OV_ENABLE_VULKAN=OFF") != std::string::npos);
#endif
}

void testShutdownIsIdempotent() {
  FakeProvider provider;
  provider.devices = {device("CPU Vulkan", ov::VulkanDeviceType::Cpu, 1, 1)};
  auto info = ov::detail::discoverVulkan(provider, {});
  CHECK(info.status == ov::VulkanRuntimeStatus::Ok);
  ov::detail::cleanupVulkanProvider(provider, info);
  ov::detail::cleanupVulkanProvider(provider, info);
  CHECK(provider.destroyCalls == 1);
  CHECK(provider.unloadCalls == 1);
  CHECK(!info.instanceCreated);
  CHECK(!info.loaderLoaded);
}

} // namespace

int main() {
  testSelectionIsDeterministicAndExplained();
  testMissingLoaderAndInitializationFailure();
  testEnumerationFailureAndPartialCleanup();
  testFeatureAndApiRejections();
  testSoftwareFallbackRemainsFunctional();
  testShutdownIsIdempotent();

  if (failures != 0) {
    std::fprintf(stderr, "%d Vulkan runtime test failure(s)\n", failures);
    return 1;
  }
  std::puts("Vulkan runtime tests passed");
  return 0;
}
