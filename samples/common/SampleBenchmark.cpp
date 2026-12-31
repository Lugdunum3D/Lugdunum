#include "SampleBenchmark.hpp"
#include "SampleRevision.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <ctime>
#include <iomanip>
#include <locale>
#include <sstream>
#include <utility>
#include <imgui.h>
#include <lug/Graphics/Render/Light.hpp>
#include <lug/Graphics/Vulkan/API/RTTI/Enum.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/System/Logger/Logger.hpp>
#if defined(LUG_SYSTEM_WINDOWS)
#include <direct.h>
#else
#include <sys/stat.h>
#endif

namespace {

std::string outputPath(const char* sample, bool culling) {
    const auto now = std::chrono::system_clock::now();
    const auto seconds = std::chrono::system_clock::to_time_t(now);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    std::tm local{};
#if defined(LUG_SYSTEM_WINDOWS)
    if (_mkdir("benchmarks") != 0 && errno != EEXIST) {
        return {};
    }
    localtime_s(&local, &seconds);
#else
    if (mkdir("benchmarks", 0755) != 0 && errno != EEXIST) {
        return {};
    }
    localtime_r(&seconds, &local);
#endif
    std::ostringstream path;
    path << "benchmarks/" << sample << (culling ? "-culling-" : "-") << std::put_time(&local, "%Y%m%d-%H%M%S")
         << '-' << std::setfill('0') << std::setw(3) << ms % 1000 << ".csv";
    return path.str();
}

std::string metadata(lug::Graphics::Vulkan::Renderer& renderer, bool vsyncRequested) {
    const auto& device = *renderer.getPhysicalDeviceInfo();
    const auto& supported = device.swapchain.presentModes;
    // The swapchain builder selects the first supported preference.
    const char* presentMode = "unknown";
    for (const auto mode : renderer.getPreferences().swapchain.presentModes) {
        if (std::find(supported.begin(), supported.end(), mode) != supported.end()) {
            presentMode = lug::Graphics::Vulkan::API::RTTI::toStr(mode);
            if (!vsyncRequested && mode == VK_PRESENT_MODE_FIFO_KHR) {
                LUG_LOG.warn("Benchmark: IMMEDIATE unavailable on this surface, falling back to FIFO (VSync on)");
            }
            break;
        }
    }

    const auto* window = static_cast<lug::Graphics::Vulkan::Render::Window*>(renderer.getWindow());
    const auto extent = window->getSwapchain().getExtent();
    std::ostringstream row;
    row.imbue(std::locale::classic());
    row << SAMPLE_REVISION << ',' << SAMPLE_BUILD_TYPE << ','
        << std::quoted(device.properties.deviceName, '"', '"') << ',' << device.properties.driverVersion << ','
        << (vsyncRequested ? 1 : 0) << ',' << presentMode << ',' << extent.width << ',' << extent.height << ','
        << (1u << static_cast<unsigned>(renderer.getAntialiasing()));
    return row.str();
}

} // namespace

bool SampleBenchmark::parseOptions(int argc, char* argv[], Options& options) {
    bool hasProfile = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--vsync" && !options.vsync) {
            options.vsync = true;
        } else if (arg == "--msaa4x" && !options.msaa4x) {
            options.msaa4x = true;
        } else if (arg == "--no-forward-plus" && !options.exhaustiveLights) {
            options.exhaustiveLights = true;
        } else if (arg == "--1080p" && !options.fullHD) {
            options.fullHD = true;
        } else if (!hasProfile && (arg == "--benchmark-lights" || arg == "--benchmark-lights-quick")) {
            options.lights = true;
            options.quick = arg == "--benchmark-lights-quick";
            hasProfile = true;
        } else if (!hasProfile && (arg == "--benchmark-postprocess" || arg == "--benchmark-postprocess-quick")) {
            options.postProcess = true;
            options.quick = arg == "--benchmark-postprocess-quick";
            hasProfile = true;
        } else if (!hasProfile && (arg == "--benchmark-shadows" || arg == "--benchmark-shadows-quick")) {
            options.shadows = Shadows::Resolution;
            options.quick = arg == "--benchmark-shadows-quick";
            hasProfile = true;
        } else if (!hasProfile && (arg == "--benchmark-shadow-filtering" || arg == "--benchmark-shadow-filtering-quick")) {
            options.shadows = Shadows::Filtering;
            options.quick = arg == "--benchmark-shadow-filtering-quick";
            hasProfile = true;
        } else if (!hasProfile && (arg == "--benchmark-shadow-cascades" || arg == "--benchmark-shadow-cascades-quick")) {
            options.shadows = Shadows::Cascades;
            options.quick = arg == "--benchmark-shadow-cascades-quick";
            hasProfile = true;
        } else if (!hasProfile && (arg == "--benchmark-shadow-sampling" || arg == "--benchmark-shadow-sampling-quick")) {
            options.shadows = Shadows::Sampling;
            options.quick = arg == "--benchmark-shadow-sampling-quick";
            hasProfile = true;
        } else if (!hasProfile && (arg == "--benchmark-inspector" || arg == "--benchmark-inspector-quick")) {
            if (++i == argc) {
                return false;
            }
            options.inspectorModes = argv[i];
            // A never creates an ImGui context. Keep it in its own process.
            if (options.inspectorModes.empty() || (options.inspectorModes != "A" &&
                options.inspectorModes.find_first_not_of("BCDEF") != std::string::npos)) {
                return false;
            }
            options.quick = arg == "--benchmark-inspector-quick";
            hasProfile = true;
        } else if (!hasProfile && (arg == "--benchmark" || arg == "--benchmark-quick" ||
                                   arg == "--benchmark-culling" || arg == "--benchmark-culling-quick")) {
            hasProfile = true;
            options.quick = arg == "--benchmark-quick" || arg == "--benchmark-culling-quick";
            options.culling = arg == "--benchmark-culling" || arg == "--benchmark-culling-quick";
        } else {
            return false;
        }
    }
    return hasProfile && ((!options.fullHD && !options.exhaustiveLights) || options.lights) &&
           (!options.msaa4x || options.postProcess || options.lights);
}

bool SampleBenchmark::parsePostProcess(int argc, char* argv[], std::unique_ptr<SampleBenchmark>& benchmark) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]).find("--benchmark") == 0) {
            Options options;
            if (!parseOptions(argc, argv, options) || !options.postProcess) {
                LUG_LOG.error("Expected --benchmark-postprocess[-quick] [--msaa4x] [--vsync]");
                return false;
            }
            benchmark = std::make_unique<SampleBenchmark>(options);
            break;
        }
    }
    return true;
}

void SampleBenchmark::add(Scenario scenario) {
    _scenarios.push_back(std::move(scenario));
}

void SampleBenchmark::addCullingPair(Scenario scenario) {
    // Alternate which state runs first to limit order bias across pairs.
    scenario.culling = (_scenarios.size() / 2) % 2 != 0;
    add(scenario);
    scenario.culling = !scenario.culling;
    add(std::move(scenario));
}

void SampleBenchmark::configurePostProcess(lug::Graphics::Renderer::InitInfo& info) const {
    using AA = lug::Graphics::Renderer::Antialiasing;
    info.gpuProfiling = true;
    info.bloomEnabled = false;
    info.antialiasing = _options.msaa4x ? AA::MSAA4X : AA::NoAA;
}

void SampleBenchmark::addPostProcessPair(Scenario scenario) {
    scenario.mode = "PostProcess";
    scenario.bloom = (_scenarios.size() / 2) % 2 != 0;
    add(scenario);
    scenario.bloom = !scenario.bloom;
    add(std::move(scenario));
}

void SampleBenchmark::addInspectorCases(Scenario scenario) {
    const char* const names[] = {"A", "B", "C", "D", "E", "F"};
    for (char mode : _options.inspectorModes) {
        scenario.mode = names[mode - 'A'];
        add(scenario);
    }
}

void SampleBenchmark::addShadowCases(Scenario scenario, lug::Graphics::Render::Light& sun, float maxDistance) {
    const auto configure = scenario.configure;
    const auto addCase = [&](ShadowBenchmark::Case test) {
        scenario.mode = test.name();
        scenario.shadow = test;
        scenario.configure = [configure, &sun, test, maxDistance]() {
            sun.setDirectionalShadowSettings(test.settings(maxDistance));
            return configure();
        };
        add(scenario);
    };
    if (isSampling()) {
        for (auto test : ShadowBenchmark::samplingCases) {
            addCase(test);
        }
    } else if (isCascades()) {
        for (auto test : ShadowBenchmark::cascadeCases) {
            addCase(test);
        }
    } else if (isFiltering()) {
        for (auto test : ShadowBenchmark::filteringCases) {
            addCase(test);
        }
    } else {
        for (auto test : ShadowBenchmark::cases) {
            addCase(test);
        }
    }
}

void SampleBenchmark::configurePresentation(lug::Graphics::Vulkan::Renderer& renderer) const {
    auto& modes = renderer.getPreferences().swapchain.presentModes;
    modes.clear();
    if (!_options.vsync) {
        modes.push_back(VK_PRESENT_MODE_IMMEDIATE_KHR);
    }
    modes.push_back(VK_PRESENT_MODE_FIFO_KHR);
}

bool SampleBenchmark::start(lug::Graphics::Vulkan::Renderer& renderer, const char* sample) {
    if (_scenarios.empty() || renderer.getWindow()->getRenderViews().empty()) {
        return false;
    }
    _scenariosPerRun = _scenarios.size();
    if (usesTimings() && !_options.quick) {
        // Three runs, with different orders to reduce thermal and position bias.
        auto order = _scenarios;
        std::reverse(order.begin(), order.end());
        _scenarios.insert(_scenarios.end(), order.begin(), order.end());
        std::reverse(order.begin(), order.end());
        std::rotate(order.begin(), order.begin() + order.size() / 2, order.end());
        _scenarios.insert(_scenarios.end(), order.begin(), order.end());
    }
    _renderer = &renderer;
    const auto extent = static_cast<lug::Graphics::Vulkan::Render::Window*>(renderer.getWindow())->getSwapchain().getExtent();
    _width = extent.width;
    _height = extent.height;
    _metadata = metadata(renderer, _options.vsync);
    if (isInspector() && _options.inspectorModes != "A") {
        if (!renderer.getRenderWindow()->initGui()) {
            return false;
        }
        // Keep the frame geometry independent of saved window layouts and user input.
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoKeyboard;
    }
    if ((isSampling() || isLights()) && !renderer.usesShadowComparison()) {
        LUG_LOG.error("Benchmark: this profile requires hardware PCF 3x3");
        return false;
    }
    if (isLights() && (_width != (_options.fullHD ? 1920u : 1280u) || _height != (_options.fullHD ? 1080u : 720u))) {
        LUG_LOG.error("Benchmark: unexpected light benchmark extent {}x{}", _width, _height);
        return false;
    }
    if (isLights()) {
        auto* view = static_cast<lug::Graphics::Vulkan::Render::View*>(renderer.getWindow()->getRenderViews().front().get());
        view->setForwardPlusEnabled(!_options.exhaustiveLights);
    }
    const auto suffix = isLights() ? "-lights" : isPostProcess() ? "-postprocess" :
                        isSampling() ? "-shadow-sampling" : isCascades() ? "-shadow-cascades" :
                        isFiltering() ? "-shadow-filtering" :
                        isShadows() ? "-shadows" : isInspector() ? "-inspector" : "";
    const auto name = std::string(sample) + suffix;
    const auto path = outputPath(name.c_str(), _options.culling);
    if (path.empty()) {
        LUG_LOG.error("Benchmark: cannot create benchmarks directory");
        return false;
    }
    _csv.imbue(std::locale::classic());
    _csv.open(path);
    _csv << "profile,revision,build_type,gpu,driver_version_raw,vsync_requested,present_mode,width,height,msaa,"
            "scenario,grid_side,helmets,mode,bloom,setup_ms,warmup_frames,warmup_ms,frames,measured_ms,"
            "fps,mean_ms,median_ms,p95_ms,p99_ms,max_ms,draw_calls,scene_draw_calls,skybox_draw_calls,"
            "post_process_draw_calls,gui_draw_calls,triangles,descriptor_sets,descriptor_pools,"
            "descriptor_capacity,cache_hits,cache_misses,cache_hit_pct";
    if (_options.culling) {
        _csv << ",view,culling,candidate_primitives,kept_primitives,culled_primitives,"
                "candidate_triangles,culled_triangles,invalid_bounds,mean_queue_build_ms";
    }
    if (isInspector()) {
        _csv << ",view,shadow_draw_calls,shadow_resolution,min_sets,max_sets,max_pools";
    }
    if (isShadows()) {
        if (isCascades()) {
            _csv << ",cascade_count,empty_layers,shadow_memory_bytes,split_lambda,transition_fraction";
            if (isSampling()) {
                _csv << ",blend_bands";
            }
            for (unsigned i = 1; i <= lug::Graphics::Render::MaxShadowCascades; ++i) {
                _csv << ",layer_" << i << "_casters,layer_" << i << "_draw_calls";
            }
        }
        if (isFiltering() || isCascades()) {
            _csv << ",shadow_filter";
        }
        _csv << ",view,run,shadow_resolution,shadow_distance,selected_casters,shadow_draw_calls";
    }
    if (isLights()) {
        _csv << ",local_lights,point_lights,spot_lights,candidate_lights,kept_lights,culled_lights"
                ",forward_plus_enabled,forward_plus_views,median_light_upload_ms,p95_light_upload_ms";
    }
    if (isPostProcess() || isLights()) {
        _csv << ",view,run,shadow_layers,shadow_draw_calls";
    }
    if (usesTimings()) {
        _csv << ",first_frame,last_frame,gpu_samples,gpu_missing";
        for (const auto* metric : {"cpu_queue", "gpu_forward", "gpu_scene", "gpu_shadow", "gpu_geometry",
                                   "gpu_resolve", "gpu_bloom", "gpu_tone_mapping", "gpu_view"}) {
            for (const auto* stat : {"mean", "median", "p95", "p99"}) {
                _csv << ',' << metric << '_' << stat << "_ms";
            }
        }
    }
    _csv << '\n' << std::fixed << std::setprecision(4) << std::flush;
    if (!_csv) {
        LUG_LOG.error("Benchmark: cannot write {}", path);
        return false;
    }
    LUG_LOG.info("Benchmark: {} scenarios, output {}", _scenarios.size(), path);
    _times.reserve(1024);
    return prepare();
}

bool SampleBenchmark::prepare() {
    const auto& scenario = _scenarios[_index];
    LUG_LOG.info("Benchmark [{}/{}] {}, culling {}", _index + 1, _scenarios.size(), scenario.view,
                 scenario.culling ? "on" : "off");
    if (isLights()) {
        LUG_LOG.info("Lights: {} / {} local ({} spots)", scenario.mode, scenario.localLights, scenario.spotLights());
    }
    if (scenario.gridSide) {
        LUG_LOG.info("Grid {}x{}, {}, bloom {}", scenario.gridSide, scenario.gridSide,
                     scenario.mode, scenario.bloom ? "on" : "off");
    }

    const auto start = std::chrono::steady_clock::now();
    _renderer->getWindow()->getRenderViews().front()->setFrustumCullingEnabled(scenario.culling);
    if (isPostProcess()) {
        _renderer->isBloomEnabled(scenario.bloom);
    }
    if (!scenario.configure()) {
        LUG_LOG.error("Benchmark: failed to configure scenario {}", _index + 1);
        return false;
    }
    _setupMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    _discardFirst = true;
    if (isInspector()) {
        using Mode = lug::Graphics::Vulkan::Gui::DepthDisplay::Mode;
        const char mode = scenario.mode[0];
        _inspector.setPreview(mode >= 'E' ? Mode::FalseColor : Mode::Inverted, mode == 'F' ? 4 : 1, mode != 'C');
        _statsOverlay.reset();
        LUG_LOG.info("Inspector: {} / {}", scenario.view, mode);
    }
    if (usesTimings()) {
        _samples = {};
        _drainRemaining = 0;
    }
    if (isShadows()) {
        LUG_LOG.info("Shadows: {} / {} / {} px / {} layers / {}", scenario.view, scenario.mode, scenario.shadow.resolution,
                     scenario.shadow.resolution ? scenario.shadow.cascadeCount : 0, ShadowBenchmark::filterName(scenario.shadow.filterMask()));
    }
    _warmupFrames = 0;
    _warmupMs = _measuredMs = 0;
    _times.clear();
    _lightTimes.clear();
    _hits = _misses = 0;
    _queueBuildMs = 0;
    return true;
}

bool SampleBenchmark::tick(const lug::Graphics::RenderStats& stats, double elapsedMs) {
    // The counters describe the previous presentation. Draw the new scenario only after advancing.
    if (!advance(stats, elapsedMs)) {
        return false;
    }
    if (isInspector() && _options.inspectorModes != "A") {
        drawInspector(stats);
    }
    return true;
}

void SampleBenchmark::drawInspector(const lug::Graphics::RenderStats& stats) {
    auto& window = *_renderer->getRenderWindow();
    auto& view = *window.getRenderViews().front();
    _statsOverlay.record(stats);
    ImGui::SetNextWindowPos({12.f, 12.f});
    ImGui::SetNextWindowSizeConstraints({280.f, 0.f}, {280.f, ImGui::GetIO().DisplaySize.y - 24.f});
    ImGui::SetNextWindowBgAlpha(0.92f);
    if (ImGui::Begin("Render stats", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        _statsOverlay.draw(view);
    }
    ImGui::End();
    if (_scenarios[_index].mode[0] != 'B') {
        _inspector.draw(window, view, stats.frame);
    }
}

bool SampleBenchmark::advance(const lug::Graphics::RenderStats& stats, double elapsedMs) {
    if (stats.frame.frameNumber == _lastFrame) {
        return true;
    }
    _lastFrame = stats.frame.frameNumber;
    const auto* window = static_cast<lug::Graphics::Vulkan::Render::Window*>(_renderer->getWindow());
    const auto extent = window->getSwapchain().getExtent();
    if (extent.width != _width || extent.height != _height) {
        LUG_LOG.error("Benchmark: window resized during measurement");
        return false;
    }

    // The first interval may include the previous CSV write and all scene setup.
    if (_discardFirst) {
        _discardFirst = false;
        return true;
    }
    // Give each new camera time to settle before measuring its zero-light reference.
    const bool prime = _options.quick && ((isSampling() && _index == 0) ||
        (isLights() && (_index == 0 || std::strcmp(_scenarios[_index].view, _scenarios[_index - 1].view) != 0)));
    const double warmupMs = prime ? 5000.0 : (_options.quick ? 250.0 : 3000.0);
    if (_warmupFrames < 5 || _warmupMs < warmupMs) {
        ++_warmupFrames;
        _warmupMs += elapsedMs;
        return true;
    }

    if (isShadows()) {
        const auto& test = _scenarios[_index].shadow;
        const auto resolution = test.resolution;
        const auto& frame = stats.frame;
        if ((isFiltering() || isSampling()) && frame.shadowFilterMask != test.filterMask()) {
            LUG_LOG.error("Benchmark: expected shadow filter {}, renderer submitted {}",
                          ShadowBenchmark::filterName(test.filterMask()), ShadowBenchmark::filterName(frame.shadowFilterMask));
            return false;
        }
        const auto& view = *window->getRenderViews().front();
        if (isCascades()) {
            if (view.getShadowDebugMode() != lug::Graphics::Render::ShadowDebugMode::Normal ||
                !ShadowBenchmark::matchesCascades(test, view.getShadowCascades(), frame)) {
                LUG_LOG.error("Benchmark: inconsistent cascade data for frame {} ({} layers, {} draws, {} bytes, {} bands)",
                              frame.frameNumber, frame.shadowLayers, frame.shadowDrawCalls,
                              frame.shadowMaps.allocatedBytes, frame.shadowMaps.blendBands);
                return false;
            }
        } else if (frame.guiDrawCalls || view.getShadowCascade().mapResolution != resolution ||
                   (frame.shadowDrawCalls != 0) != (resolution != 0)) {
            LUG_LOG.error("Benchmark: unexpected GUI, shadow pass or cascade resolution");
            return false;
        }
    }
    if (usesTimings()) {
        const auto& frame = stats.frame;
        const auto& scenario = _scenarios[_index];
        if (isLights()) {
            const auto& c = frame.culling;
            const auto& view = *window->getRenderViews().front();
            // The ambient and moon are global and must survive the live frustum test.
            if (c.candidateLights != scenario.localLights + 2 || c.culledLights > scenario.localLights ||
                (std::strcmp(scenario.mode, "Overlapping") == 0 && c.culledLights != 0) ||
                !view.isFrustumCullingEnabled() || !frame.shadowDrawCalls ||
                !ShadowBenchmark::matchesCascades(scenario.shadow, view.getShadowCascades(), frame)) {
                LUG_LOG.error("Benchmark: invalid lights or moon shadows in {} / {} ({} candidates, {} culled)",
                              scenario.view, scenario.mode, c.candidateLights, c.culledLights);
                return false;
            }
        }
        const bool shadows = isShadows() ? scenario.shadow.resolution != 0 : frame.shadowLayers != 0;
        if (frame.guiDrawCalls || !frame.sceneDrawCalls || !frame.postProcessDrawCalls ||
            (frame.postProcessDrawCalls > 1) != scenario.bloom ||
            (!_drainRemaining && !_samples.measure(frame)) ||
            !_samples.collect(frame.gpu, shadows, _options.msaa4x, scenario.bloom)) {
            LUG_LOG.error("Benchmark: invalid frame sequence or GPU sample for frame {}", frame.gpu.frameNumber);
            return false;
        }
        if (_drainRemaining) {
            // Keep the same scene active until the last measured submissions have retired.
            if (--_drainRemaining && _samples.missing()) {
                return true;
            }
            if (_samples.forward.empty()) {
                LUG_LOG.error("Benchmark: no valid GPU timestamps for scenario {}", _index + 1);
                return false;
            }
            if (_samples.missing()) {
                if (isCascades() || isPostProcess() || isLights()) {
                    LUG_LOG.error("Benchmark: incomplete GPU timings, {} missing GPU samples", _samples.missing());
                    return false;
                }
                LUG_LOG.warn("Benchmark: {} missing GPU samples", _samples.missing());
            }
            return finishScenario(_lastMeasured);
        }
    }
    if (isInspector()) {
        const auto sets = stats.resources.descriptorSets;
        const auto pools = stats.resources.descriptorPools;
        _minSets = _times.empty() ? sets : std::min(_minSets, sets);
        _maxSets = _times.empty() ? sets : std::max(_maxSets, sets);
        _maxPools = _times.empty() ? pools : std::max(_maxPools, pools);
        if (!stats.frame.shadowDrawCalls || (stats.frame.guiDrawCalls == 0) != (_options.inspectorModes == "A")) {
            LUG_LOG.error("Benchmark: missing shadow pass or unexpected GUI state");
            return false;
        }
    }
    _times.push_back(elapsedMs);
    if (isLights()) _lightTimes.push_back(stats.frame.lightGridMs);
    _measuredMs += elapsedMs;
    _queueBuildMs += stats.frame.culling.queueBuildTimeMs;
    _hits += stats.frame.descriptorCacheHits;
    _misses += stats.frame.descriptorCacheMisses;
    if (_times.size() < 10 || _measuredMs < (_options.quick ? 1000.0 : 10000.0)) {
        return true;
    }
    if (usesTimings() && _samples.missing()) {
        _lastMeasured = stats;
        // Bound the drain even when timestamps are unsupported or one image stops circulating.
        _drainRemaining = 2 * window->getSwapchain().getImages().size() + 1;
        return true;
    }
    return finishScenario(stats);
}

bool SampleBenchmark::finishScenario(const lug::Graphics::RenderStats& stats) {
    if (!writeResult(stats)) {
        return false;
    }
    if (++_index == _scenarios.size()) {
        _csv.close();
        if (_csv.fail()) {
            LUG_LOG.error("Benchmark: failed to close CSV");
        } else {
            LUG_LOG.info("Benchmark complete: {} scenarios", _index);
        }
        return false;
    }
    return prepare();
}

bool SampleBenchmark::writeResult(const lug::Graphics::RenderStats& stats) {
    const auto& scenario = _scenarios[_index];
    const auto side = scenario.gridSide;
    const auto& frame = stats.frame;
    const auto& resources = stats.resources;
    std::sort(_times.begin(), _times.end());
    const auto n = _times.size();
    const double mean = _measuredMs / n;
    const double median = (_times[(n - 1) / 2] + _times[n / 2]) * 0.5;
    // Nearest rank, including for the short quick runs.
    const auto percentile = [&](std::size_t p) { return _times[(p * n - 1) / 100]; };

    // Geometry and resource counts describe the last measured frame. Cache totals span the run.
    _csv << (_options.quick ? "quick" : "full") << ',' << _metadata << ',' << _index + 1 << ',';
    if (side) {
        _csv << side << ',' << side * side;
    } else {
        _csv << ',';
    }
    _csv << ',' << scenario.mode << ',' << (scenario.bloom ? 1 : 0)
         << ',' << _setupMs << ',' << _warmupFrames << ',' << _warmupMs << ',' << n << ',' << _measuredMs
         << ',' << 1000.0 / mean << ',' << mean << ',' << median << ',' << percentile(95) << ',' << percentile(99)
         << ',' << _times.back() << ',' << frame.drawCalls << ',' << frame.sceneDrawCalls << ','
         << frame.skyBoxDrawCalls << ',' << frame.postProcessDrawCalls << ',' << frame.guiDrawCalls
         << ',' << frame.triangles << ',' << resources.descriptorSets << ',' << resources.descriptorPools
         << ',' << resources.descriptorSetCapacity << ',' << _hits << ',' << _misses << ',';
    if (_hits + _misses > 0) {
        _csv << 100.0 * _hits / (_hits + _misses);
    }
    if (_options.culling) {
        const auto& c = frame.culling;
        _csv << ',' << scenario.view << ',' << (scenario.culling ? 1 : 0) << ',' << c.candidatePrimitiveSets
             << ',' << c.candidatePrimitiveSets - c.culledPrimitiveSets << ',' << c.culledPrimitiveSets
             << ',' << c.candidateTriangles << ',' << c.culledTriangles << ',' << c.invalidBounds
             << ',' << std::setprecision(6) << _queueBuildMs / n << std::setprecision(4);
    }
    if (isInspector()) {
        const auto& cascade = _renderer->getWindow()->getRenderViews().front()->getShadowCascade();
        _csv << ',' << scenario.view << ',' << frame.shadowDrawCalls << ',' << cascade.mapResolution
             << ',' << _minSets << ',' << _maxSets << ',' << _maxPools;
    }
    if (isShadows()) {
        const auto& cascades = _renderer->getWindow()->getRenderViews().front()->getShadowCascades();
        const auto count = cascades.layout.count;
        const auto& last = cascades.layers[count ? count - 1 : 0];
        uint64_t selected = 0;
        for (uint32_t i = 0; i < count; ++i) {
            selected += frame.shadowMaps.layers[i].selectedCasters;
        }
        if (isCascades()) {
            const auto settings = scenario.shadow.settings(last.splitFar);
            _csv << ',' << frame.shadowLayers << ',' << frame.shadowMaps.emptyLayers << ',' << frame.shadowMaps.allocatedBytes
                 << ',' << settings.splitLambda << ',' << settings.transitionFraction;
            if (isSampling()) {
                _csv << ',' << frame.shadowMaps.blendBands;
            }
            for (uint32_t i = 0; i < frame.shadowMaps.layers.size(); ++i) {
                if (i < count) {
                    const auto& layer = frame.shadowMaps.layers[i];
                    _csv << ',' << layer.selectedCasters << ',' << layer.drawCalls;
                } else {
                    _csv << ",,"; // Distinguish an inactive layer from a zero-draw clear.
                }
            }
        }
        if (isFiltering() || isCascades()) {
            _csv << ',' << ShadowBenchmark::filterName(frame.shadowFilterMask);
        }
        _csv << ',' << scenario.view << ',' << 1 + _index / _scenariosPerRun
             << ',' << last.mapResolution << ',' << last.splitFar
             << ',' << selected << ',' << frame.shadowDrawCalls;
    }
    if (isLights()) {
        const auto& c = frame.culling;
        _csv << ',' << scenario.localLights << ',' << scenario.localLights - scenario.spotLights()
             << ',' << scenario.spotLights() << ',' << c.candidateLights
             << ',' << c.candidateLights - c.culledLights << ',' << c.culledLights;
        const auto upload = ShadowBenchmark::summarize(_lightTimes);
        _csv << ',' << !_options.exhaustiveLights << ',' << frame.forwardPlusViews
             << ',' << std::setprecision(6) << upload.median << ',' << upload.p95 << std::setprecision(4);
    }
    if (isPostProcess() || isLights()) {
        _csv << ',' << scenario.view << ',' << 1 + _index / _scenariosPerRun
             << ',' << frame.shadowLayers << ',' << frame.shadowDrawCalls;
    }
    if (usesTimings()) {
        _csv << ',' << _samples.firstFrame << ',' << frame.frameNumber
             << ',' << _samples.forward.size() << ',' << _samples.missing();
        for (auto* values : {&_samples.queue, &_samples.forward, &_samples.scene, &_samples.shadow,
                             &_samples.geometry, &_samples.resolve, &_samples.bloom, &_samples.toneMapping, &_samples.view}) {
            const auto times = ShadowBenchmark::summarize(*values);
            _csv << ',' << times.mean << ',' << times.median << ',' << times.p95 << ',' << times.p99;
        }
    }
    _csv << '\n' << std::flush;
    if (!_csv) {
        LUG_LOG.error("Benchmark: CSV write failed for scenario {}", _index + 1);
        return false;
    }
    LUG_LOG.info("Benchmark: {} frames, {:.1f} FPS, mean {:.2f} ms, p99 {:.2f} ms",
                 n, 1000.0 / mean, mean, percentile(99));
    return true;
}
