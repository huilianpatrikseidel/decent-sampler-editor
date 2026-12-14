#include "BundleExporter.h"

#include <cstring>
#include <miniz.h>
#include <unordered_set>

#include "common/Md5.h"
#include "common/Utf8.h"
#include "core/ProjectSerializer.h"
#include "FlacEncoder.h"
#include "transpilers/DecentSamplerTranspiler.h"
#include "transpilers/SfzTranspiler.h"

namespace {

BundleExporter::BackgroundRasterizer s_rasterizer;

void pushBe32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void writePngChunk(std::vector<uint8_t>& out, const char type[4], const uint8_t* data, size_t len) {
    pushBe32(out, static_cast<uint32_t>(len));
    const size_t typePos = out.size();
    out.insert(out.end(), type, type + 4);
    if (data && len > 0) out.insert(out.end(), data, data + len);
    const mz_ulong crc = mz_crc32(MZ_CRC32_INIT, out.data() + typePos, 4 + len);
    pushBe32(out, static_cast<uint32_t>(crc));
}

std::vector<uint8_t> buildFallbackPng(int width, int height) {
    const uint32_t w = static_cast<uint32_t>(std::max(1, width));
    const uint32_t h = static_cast<uint32_t>(std::max(1, height));

    const size_t stride = 1u + static_cast<size_t>(w) * 4u;
    std::vector<uint8_t> raw(stride * static_cast<size_t>(h), 0);
    for (uint32_t y = 0; y < h; ++y) {
        uint8_t* row = raw.data() + static_cast<size_t>(y) * stride;
        row[0] = 0; // filter None
        for (uint32_t x = 0; x < w; ++x) {
            row[1 + x * 4 + 0] = 0x1E;
            row[1 + x * 4 + 1] = 0x20;
            row[1 + x * 4 + 2] = 0x24;
            row[1 + x * 4 + 3] = 0xFF;
        }
    }

    mz_ulong compBound = mz_compressBound(static_cast<mz_ulong>(raw.size()));
    std::vector<uint8_t> compressed(static_cast<size_t>(compBound));
    if (mz_compress(compressed.data(), &compBound, raw.data(), static_cast<mz_ulong>(raw.size())) != MZ_OK) {
        return {};
    }
    compressed.resize(static_cast<size_t>(compBound));

    std::vector<uint8_t> png;
    png.reserve(compressed.size() + 64);
    static constexpr uint8_t kSig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    png.insert(png.end(), kSig, kSig + 8);

    std::vector<uint8_t> ihdr;
    pushBe32(ihdr, w);
    pushBe32(ihdr, h);
    ihdr.push_back(8); // bit depth
    ihdr.push_back(6); // RGBA
    ihdr.push_back(0);
    ihdr.push_back(0);
    ihdr.push_back(0);
    writePngChunk(png, "IHDR", ihdr.data(), ihdr.size());
    writePngChunk(png, "IDAT", compressed.data(), compressed.size());
    writePngChunk(png, "IEND", nullptr, 0);
    return png;
}

} // namespace

void BundleExporter::setRasterizer(BackgroundRasterizer r) {
    s_rasterizer = std::move(r);
}

std::string BundleExporter::getSafeExportName(std::string_view originalPath, bool asFlac) {
    const std::string hash = ds::Md5::hexHash(originalPath).substr(0, 8);
    std::string ext = ds::extensionLowerOf(originalPath);
    if (asFlac) ext = "flac";
    if (ext.empty()) ext = "wav";
    return ds::completeBaseNameOf(originalPath) + "_" + hash + "." + ext;
}

std::string BundleExporter::getBundleSampleName(std::string_view originalPath) {
    return getSafeExportName(originalPath, FlacEncoder::canEncode(originalPath));
}

bool BundleExporter::exportToDsPreset(const ProjectManager* pm, std::string_view outputPath, std::string& errorMsg) {
    if (!pm) {
        errorMsg = "ProjectManager is null.";
        return false;
    }

    const std::string parentDir = ds::parentDirOf(outputPath);
    if (!parentDir.empty()) {
        ds::createDirectories(parentDir);
    }

    DecentSamplerTranspiler transpiler;
    const std::string xmlContent = transpiler.generate(pm, false);
    if (!ds::writeFileText(outputPath, xmlContent)) {
        errorMsg = "Failed to write .dspreset file to disk: " + std::string(outputPath);
        return false;
    }
    return true;
}

bool BundleExporter::exportToDecentSampler(const ProjectManager* pm, std::string_view outputPath, std::string& errorMsg) {
    if (!pm) {
        errorMsg = "ProjectManager is null.";
        return false;
    }

    mz_zip_archive zip_archive{};
    const std::string outPathStr(outputPath);
    if (!mz_zip_writer_init_file(&zip_archive, outPathStr.c_str(), 0)) {
        errorMsg = "Failed to create .dslibrary/.dsbundle file: " + outPathStr;
        return false;
    }

    std::unordered_set<std::string> allSamplePaths;
    std::unordered_set<std::string> allRawAssetPaths; // wavetables, IRs, filmstrips, button/image assets

    const int numPresets = pm->getPresetManager()->getPresetCount();
    for (int i = 0; i < numPresets; ++i) {
        ProjectManager pmTemp;
        pmTemp.setSignalsBlocked(true);
        pmTemp.clearProjectNodes();
        pmTemp.setProjectBaseDir(pm->getProjectBaseDir());
        ProjectSerializer::deserializeState(&pmTemp, pm->getPresetManager()->getPresetState(i));

        std::string bgName = pm->getPresetManager()->getPresetName(i);
        if (bgName.empty()) bgName = "background";
        bgName += ".png";

        DecentSamplerTranspiler transpiler;
        const std::string xmlContent = transpiler.generate(&pmTemp, true, "", bgName);

        std::vector<uint8_t> bgData;
        const std::string customBgPath = pm->resolveAssetPath(pmTemp.getUiState()->getBgImage());
        if (!customBgPath.empty() && ds::fileExists(customBgPath)) {
            ds::readFileBytes(customBgPath, bgData);
        }
        if (bgData.empty() && s_rasterizer) {
            bgData = s_rasterizer(&pmTemp);
        }
        if (bgData.empty()) {
            bgData = buildFallbackPng(pmTemp.getUiState()->getWidth(), pmTemp.getUiState()->getHeight());
        }

        if (!bgData.empty()) {
            mz_zip_writer_add_mem(&zip_archive, bgName.c_str(), bgData.data(), bgData.size(), MZ_DEFAULT_COMPRESSION);
        }

        std::string dspresetName = pm->getPresetManager()->getPresetName(i) + ".dspreset";
        if (dspresetName == ".dspreset") dspresetName = "instrument.dspreset";

        if (!mz_zip_writer_add_mem(&zip_archive, dspresetName.c_str(),
                                   xmlContent.data(), xmlContent.size(), MZ_DEFAULT_COMPRESSION)) {
            errorMsg = "Failed to add preset XML to bundle.";
            mz_zip_writer_end(&zip_archive);
            return false;
        }

        // Collect all audio & DSP assets
        for (const auto& [nid, node] : pmTemp.getAllNodes()) {
            (void)nid;
            if (node->type == "SampleGroup") {
                const auto* sg = static_cast<const SampleGroup*>(node.get());
                for (const Zone& z : sg->zones) {
                    if (!z.samplePath.empty()) allSamplePaths.insert(z.samplePath);
                }
                if (sg->isOscillator && sg->oscParams.waveform == "wavetable" &&
                    !sg->oscParams.wavetableFile.empty()) {
                    allRawAssetPaths.insert(sg->oscParams.wavetableFile);
                }
            } else if (node->type == "Reverb") {
                const auto* r = static_cast<const ReverbNode*>(node.get());
                if (!r->irPath.empty()) allRawAssetPaths.insert(r->irPath);
            }
        }

        // Collect ALL UI visual assets (knobs, sliders, buttons, images, multiFrameImages)
        for (const auto& [cid, comp] : pmTemp.getAllUiComponents()) {
            (void)cid;
            if (comp->type == "UiKnob") {
                const auto* k = static_cast<const UiKnob*>(comp.get());
                if (!k->filmstripPath.empty()) allRawAssetPaths.insert(k->filmstripPath);
            } else if (comp->type == "UiSlider") {
                const auto* s = static_cast<const UiSlider*>(comp.get());
                if (!s->filmstripPath.empty()) allRawAssetPaths.insert(s->filmstripPath);
            } else if (comp->type == "UiButton") {
                const auto* b = static_cast<const UiButton*>(comp.get());
                if (!b->mainImage.empty()) allRawAssetPaths.insert(b->mainImage);
                if (!b->hoverImage.empty()) allRawAssetPaths.insert(b->hoverImage);
                if (!b->clickImage.empty()) allRawAssetPaths.insert(b->clickImage);
                for (const auto& st : b->states) {
                    if (!st.mainImage.empty()) allRawAssetPaths.insert(st.mainImage);
                    if (!st.hoverImage.empty()) allRawAssetPaths.insert(st.hoverImage);
                    if (!st.clickImage.empty()) allRawAssetPaths.insert(st.clickImage);
                }
            } else if (comp->type == "UiImage") {
                const auto* img = static_cast<const UiImage*>(comp.get());
                if (!img->imagePath.empty()) allRawAssetPaths.insert(img->imagePath);
            } else if (comp->type == "UiMultiFrameImage") {
                const auto* mimg = static_cast<const UiMultiFrameImage*>(comp.get());
                if (!mimg->imagePath.empty()) allRawAssetPaths.insert(mimg->imagePath);
            }
        }
    }

    // Encode or copy audio samples
    for (const std::string& path : allSamplePaths) {
        const std::string resolved = pm->resolveAssetPath(path);
        const std::string safeName = getBundleSampleName(path);
        std::vector<uint8_t> data;

        if (FlacEncoder::canEncode(resolved)) {
            if (!FlacEncoder::encodeFile(resolved, data)) {
                errorMsg = "Failed to encode audio file " + resolved + " as FLAC.";
                mz_zip_writer_end(&zip_archive);
                return false;
            }
        } else {
            if (!ds::readFileBytes(resolved, data)) {
                errorMsg = "Error: Could not read audio file " + resolved;
                mz_zip_writer_end(&zip_archive);
                return false;
            }
        }

        const mz_uint level = ds::endsWithIgnoreCase(safeName, ".flac")
            ? MZ_NO_COMPRESSION : MZ_DEFAULT_COMPRESSION;
        if (!mz_zip_writer_add_mem(&zip_archive, safeName.c_str(), data.data(), data.size(), level)) {
            errorMsg = "Failed to add audio file " + safeName + " to bundle.";
            mz_zip_writer_end(&zip_archive);
            return false;
        }
    }

    // Add wavetables, convolution IRs, filmstrips, button & image assets under their exact safe names
    for (const std::string& path : allRawAssetPaths) {
        const std::string resolved = pm->resolveAssetPath(path);
        std::vector<uint8_t> data;
        if (!ds::readFileBytes(resolved, data)) {
            errorMsg = "Error: Could not read asset file " + resolved;
            mz_zip_writer_end(&zip_archive);
            return false;
        }
        const std::string safeName = getSafeExportName(path, false);
        if (!mz_zip_writer_add_mem(&zip_archive, safeName.c_str(), data.data(), data.size(), MZ_DEFAULT_COMPRESSION)) {
            errorMsg = "Failed to add asset file " + safeName + " to bundle.";
            mz_zip_writer_end(&zip_archive);
            return false;
        }
    }

    mz_zip_writer_finalize_archive(&zip_archive);
    mz_zip_writer_end(&zip_archive);
    return true;
}

bool BundleExporter::exportToSfz(const ProjectManager* pm, std::string_view outputPath, std::string& errorMsg) {
    if (!pm) {
        errorMsg = "ProjectManager is null.";
        return false;
    }

    const std::string baseName = ds::completeBaseNameOf(outputPath);
    const std::string parentDir = ds::parentDirOf(outputPath);
    const std::string sampleDirName = baseName + "_Samples";
    const std::string sampleDirPath = ds::joinPath(parentDir, sampleDirName);

    if (!ds::createDirectories(sampleDirPath)) {
        errorMsg = "Failed to create samples directory: " + sampleDirPath;
        return false;
    }

    std::unordered_set<std::string> allSamplePaths;
    const int numPresets = pm->getPresetManager()->getPresetCount();

    for (int i = 0; i < numPresets; ++i) {
        ProjectManager pmTemp;
        pmTemp.setSignalsBlocked(true);
        pmTemp.clearProjectNodes();
        pmTemp.setProjectBaseDir(pm->getProjectBaseDir());
        ProjectSerializer::deserializeState(&pmTemp, pm->getPresetManager()->getPresetState(i));

        SfzTranspiler transpiler;
        const std::string sfzContent = transpiler.generate(&pmTemp, false, sampleDirName + "/");

        std::string sfzPath;
        if (numPresets == 1) {
            sfzPath = std::string(outputPath);
        } else {
            std::string sfzName = pm->getPresetManager()->getPresetName(i) + ".sfz";
            if (sfzName == ".sfz") sfzName = baseName + ".sfz";
            sfzPath = ds::joinPath(parentDir, sfzName);
        }
        if (!ds::writeFileText(sfzPath, sfzContent)) {
            errorMsg = "Failed to write SFZ file to disk: " + sfzPath;
            return false;
        }

        for (const auto& [nid, node] : pmTemp.getAllNodes()) {
            (void)nid;
            if (node->type == "SampleGroup") {
                const auto* sg = static_cast<const SampleGroup*>(node.get());
                for (const Zone& z : sg->zones) {
                    if (!z.samplePath.empty()) allSamplePaths.insert(z.samplePath);
                }
            }
        }
    }

    for (const std::string& path : allSamplePaths) {
        const std::string resolved = pm->resolveAssetPath(path);
        const std::string safeName = getSafeExportName(path, false);
        const std::string destPath = ds::joinPath(sampleDirPath, safeName);
        if (!ds::fileExists(destPath)) {
            if (!ds::copyFile(resolved, destPath, true)) {
                errorMsg = "Failed to copy sample " + resolved + " to " + destPath;
                return false;
            }
        }
    }

    return true;
}
