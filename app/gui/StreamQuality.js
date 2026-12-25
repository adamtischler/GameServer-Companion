.pragma library

// The picture choices offered in simple settings. They only ever write the
// ordinary stream preferences, so advanced settings show exactly what is used.
var Custom = 0
var Best = 1
var Balanced = 2
var DataSaver = 3

function screen(system) {
    var best = { width: 0, height: 0, refresh: 0 }
    for (var i = 0; ; ++i) {
        var size = system.getNativeResolution(i)
        if (!size || size.width === 0) break
        if (size.width * size.height > best.width * best.height) { best.width = size.width; best.height = size.height }
        best.refresh = Math.max(best.refresh, system.getRefreshRate(i))
    }
    return best
}

// Fit inside a limit without changing the shape, on the even sizes encoders need.
function fit(width, height, maxWidth, maxHeight) {
    var factor = Math.min(1, maxWidth / width, maxHeight / height)
    return { width: Math.round(width * factor / 2) * 2, height: Math.round(height * factor / 2) * 2 }
}

// Returns null when there is nothing to work from, such as an unknown screen.
function valuesFor(mode, preferences, system) {
    var native = screen(system)
    if (mode === Custom || native.width === 0) return null
    var portrait = native.height > native.width
    var limit = mode === Best ? [3840, 2160] : mode === Balanced ? [1920, 1080] : [1280, 720]
    // Ultrawide screens keep their full width; only the pixel count matters.
    if (mode === Best && native.width * native.height <= limit[0] * limit[1]) limit = [native.width, native.height]
    else if (portrait) limit.reverse()
    var size = fit(native.width, native.height, limit[0], limit[1])
    var decoder = system.maximumResolution
    if (decoder && decoder.width > 0) size = fit(size.width, size.height, decoder.width, decoder.height)

    var fastest = native.refresh > 1 ? native.refresh : 60
    var fps = mode === Best || fastest < 60 ? preferences.maximumFps(fastest) : 60
    var normal = preferences.getDefaultBitrate(size.width, size.height, fps, preferences.enableYUV444)
    return {
        width: size.width, height: size.height, fps: fps,
        followsScreenRate: mode === Best || fastest < 60,
        bitrateKbps: mode === DataSaver ? Math.min(5000, normal) : normal
    }
}

function usesPyroWave(preferences) { return preferences.videoCodecConfig === preferences.VCC_FORCE_PYROWAVE }

function apply(preferences, system) {
    if (preferences.uiPictureMode === Custom) return
    system.refreshDisplays()
    var wanted = valuesFor(preferences.uiPictureMode, preferences, system)
    if (!wanted) return
    preferences.width = wanted.width
    preferences.height = wanted.height
    preferences.customFps = false
    preferences.fpsPreset = wanted.followsScreenRate ? preferences.MaximumFpsPreset : preferences.ExplicitFpsPreset
    preferences.fps = wanted.fps
    // PyroWave needs far more bandwidth than these choices describe, so leave
    // its own bitrate alone.
    if (usesPyroWave(preferences)) return
    preferences.autoAdjustBitrate = preferences.uiPictureMode !== DataSaver
    preferences.bitrateKbps = wanted.bitrateKbps
}

// The same rule as the full settings: a rate that was the screen's maximum
// stays the maximum, and a chosen rate stays as chosen.
function setVariableRefresh(preferences, system, enabled) {
    preferences.enableVrr = enabled
    if (preferences.uiPictureMode !== Custom) { apply(preferences, system); return }
    if (preferences.customFps || preferences.fpsPreset === preferences.ExplicitFpsPreset) return
    var refresh = screen(system).refresh
    if (refresh < 2) return
    var fps = preferences.fpsAfterVrrToggle(refresh, enabled)
    if (fps === preferences.fps) return
    preferences.fpsPreset = preferences.MaximumFpsPreset
    preferences.fps = fps
    if (preferences.autoAdjustBitrate && !usesPyroWave(preferences))
        preferences.bitrateKbps = preferences.getDefaultBitrate(preferences.width, preferences.height, fps, preferences.enableYUV444)
}

// Editing the same values by hand ends the choice instead of being overwritten.
function matches(preferences, system) {
    var wanted = valuesFor(preferences.uiPictureMode, preferences, system)
    if (!wanted) return true
    return preferences.width === wanted.width && preferences.height === wanted.height &&
           preferences.fps === wanted.fps && !preferences.customFps &&
           (usesPyroWave(preferences) || preferences.bitrateKbps === wanted.bitrateKbps &&
            preferences.autoAdjustBitrate === (preferences.uiPictureMode !== DataSaver))
}
