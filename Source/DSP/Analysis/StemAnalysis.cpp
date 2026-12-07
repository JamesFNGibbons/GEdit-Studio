/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
 * Modified: 2026-12-07
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "DSP/Analysis/StemAnalysis.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace gedit::dsp::analysis
{

namespace
{

constexpr double tinyEnergy = 1.0e-20;

bool cancelled(const std::atomic<bool>* flag) noexcept
{
    return flag != nullptr && flag->load(std::memory_order_relaxed);
}

/** Mean power (mean square) to dB, floored at StemLevels::silenceDb. */
double powerToDb(double power) noexcept
{
    if (power <= tinyEnergy)
        return StemLevels::silenceDb;

    return std::max(StemLevels::silenceDb, 10.0 * std::log10(power));
}

/** Energy ratio in dB: silenceDb when `numerator` is silent, 0 dB when only the reference is silent. */
double ratioDb(double numerator, double reference) noexcept
{
    if (numerator <= tinyEnergy)
        return StemLevels::silenceDb;

    if (reference <= tinyEnergy)
        return 0.0;

    return std::max(StemLevels::silenceDb, 10.0 * std::log10(numerator / reference));
}

int fftOrderFor(int blockSize) noexcept
{
    const auto order = juce::roundToInt(std::log2(static_cast<double>(std::max(64, blockSize))));
    return juce::jlimit(6, 15, order);
}

/** Writes the mono average of `audio` over [start, start + size) into `dest`, zero-padding past `numSamples`.
    Returns the mean square of the samples that exist. */
double downmixBlock(const juce::AudioBuffer<float>& audio, int start, int size, int numSamples, float* dest) noexcept
{
    const int available = juce::jlimit(0, size, numSamples - start);
    const int numChannels = audio.getNumChannels();
    const float channelGain = numChannels > 0 ? 1.0f / static_cast<float>(numChannels) : 0.0f;

    std::fill(dest, dest + size, 0.0f);

    for (int channel = 0; channel < numChannels; ++channel)
    {
        const float* source = audio.getReadPointer(channel, start);
        for (int i = 0; i < available; ++i)
            dest[i] += source[i] * channelGain;
    }

    if (available <= 0)
        return 0.0;

    double sum = 0.0;
    for (int i = 0; i < available; ++i)
        sum += static_cast<double>(dest[i]) * static_cast<double>(dest[i]);

    return sum / static_cast<double>(available);
}

/** Hann window, FFT and magnitudes in place. `data` holds 2 * fftSize floats; bins 0..fftSize/2 are valid after. */
class MagnitudeSpectrum
{
public:
    explicit MagnitudeSpectrum(int order)
        : fft(order),
          size(1 << order),
          window(static_cast<size_t>(1 << order), juce::dsp::WindowingFunction<float>::hann, false),
          data(static_cast<size_t>(2 * (1 << order)), 0.0f)
    {
    }

    int getSize() const noexcept { return size; }
    int getNumBins() const noexcept { return size / 2 + 1; }
    float* getData() noexcept { return data.data(); }

    /** Transforms the first getSize() samples of getData(). */
    void transform() noexcept
    {
        std::fill(data.begin() + size, data.end(), 0.0f);
        window.multiplyWithWindowingTable(data.data(), static_cast<size_t>(size));
        fft.performFrequencyOnlyForwardTransform(data.data(), true);
    }

private:
    juce::dsp::FFT fft;
    int size;
    juce::dsp::WindowingFunction<float> window;
    std::vector<float> data;
};

/** Spectral flatness (geometric over arithmetic mean of the power) of bins [lowBin, highBin). 1 for silence. */
double spectralFlatness(const float* magnitudes, int lowBin, int highBin) noexcept
{
    const int count = highBin - lowBin;
    if (count <= 0)
        return 1.0;

    double logSum = 0.0;
    double sum = 0.0;
    for (int bin = lowBin; bin < highBin; ++bin)
    {
        const auto power = static_cast<double>(magnitudes[bin]) * static_cast<double>(magnitudes[bin]);
        logSum += std::log(power + 1.0e-20);
        sum += power;
    }

    const auto arithmetic = sum / static_cast<double>(count);
    if (arithmetic <= 1.0e-12)
        return 1.0;

    return juce::jlimit(0.0, 1.0, std::exp(logSum / static_cast<double>(count)) / arithmetic);
}

bool isRhythmRole(StemRole role) noexcept { return role == StemRole::drums || role == StemRole::bass; }

void addStem(juce::AudioBuffer<float>& dest, const juce::AudioBuffer<float>& stem)
{
    const int stemChannels = stem.getNumChannels();
    const int numSamples = std::min(dest.getNumSamples(), stem.getNumSamples());
    if (stemChannels <= 0 || numSamples <= 0)
        return;

    for (int channel = 0; channel < dest.getNumChannels(); ++channel)
        dest.addFrom(channel, 0, stem, std::min(channel, stemChannels - 1), 0, numSamples);
}

} // namespace

//==============================================================================
StemRole stemRoleFromName(const juce::String& name)
{
    if (name.containsIgnoreCase("instrument") || name.containsIgnoreCase("karaoke"))
        return StemRole::instrumental;

    if (name.containsIgnoreCase("vocal") || name.containsIgnoreCase("vox") || name.containsIgnoreCase("acapella") ||
        name.containsIgnoreCase("voice"))
        return StemRole::vocals;

    if (name.containsIgnoreCase("drum") || name.containsIgnoreCase("perc"))
        return StemRole::drums;

    if (name.containsIgnoreCase("bass"))
        return StemRole::bass;

    return StemRole::other;
}

//==============================================================================
std::vector<TimeRange> findVocalSections(const juce::AudioBuffer<float>& vocalStem, double sampleRate,
                                         const VocalActivityOptions& options)
{
    std::vector<TimeRange> sections;

    const int numSamples = vocalStem.getNumSamples();
    if (numSamples <= 0 || vocalStem.getNumChannels() <= 0 || sampleRate <= 0.0)
        return sections;

    MagnitudeSpectrum spectrum(fftOrderFor(options.blockSize));
    const int fftSize = spectrum.getSize();
    const int hop = fftSize / 2;
    const int numBins = spectrum.getNumBins();
    const int lowBin = std::max(1, juce::roundToInt(80.0 * fftSize / sampleRate));
    const int highBin = juce::jlimit(lowBin + 1, numBins, juce::roundToInt(8000.0 * fftSize / sampleRate));

    struct Block
    {
        double levelDb = StemLevels::silenceDb;
        double flatness = 1.0;
    };

    std::vector<Block> blocks;
    blocks.reserve(static_cast<size_t>(numSamples / hop + 1));
    double loudestDb = StemLevels::silenceDb;

    for (int start = 0; start < numSamples; start += hop)
    {
        Block block;
        block.levelDb = powerToDb(downmixBlock(vocalStem, start, fftSize, numSamples, spectrum.getData()));
        spectrum.transform();
        block.flatness = spectralFlatness(spectrum.getData(), lowBin, highBin);
        loudestDb = std::max(loudestDb, block.levelDb);
        blocks.push_back(block);
    }

    const double onDb = std::max(loudestDb + options.onThresholdDb, options.absoluteFloorDb);
    const double offDb = std::min(onDb, std::max(loudestDb + options.offThresholdDb, options.absoluteFloorDb));
    const double duration = static_cast<double>(numSamples) / sampleRate;
    const double halfHopSeconds = 0.5 * static_cast<double>(hop) / sampleRate;

    // A block stands for the hop-long span around its centre.
    const auto blockCentre = [&](size_t index)
    { return (static_cast<double>(index) * hop + 0.5 * fftSize) / sampleRate; };

    const auto addSection = [&](size_t firstBlock, size_t lastBlock)
    {
        TimeRange range;
        range.startSeconds = juce::jlimit(0.0, duration, blockCentre(firstBlock) - halfHopSeconds);
        range.endSeconds = juce::jlimit(0.0, duration, blockCentre(lastBlock) + halfHopSeconds);
        if (range.endSeconds > range.startSeconds)
            sections.push_back(range);
    };

    bool active = false;
    size_t firstActive = 0;

    for (size_t i = 0; i < blocks.size(); ++i)
    {
        const auto& block = blocks[i];
        const bool tonal = block.flatness <= options.maxFlatness;

        if (!active)
        {
            if (tonal && block.levelDb >= onDb && block.levelDb > StemLevels::silenceDb)
            {
                active = true;
                firstActive = i;
            }
        }
        else if (!tonal || block.levelDb < offDb)
        {
            active = false;
            addSection(firstActive, i - 1);
        }
    }

    if (active)
        addSection(firstActive, blocks.size() - 1);

    // Join sections separated by short gaps, then drop the blips.
    std::vector<TimeRange> merged;
    for (const auto& section : sections)
    {
        if (!merged.empty() && section.startSeconds - merged.back().endSeconds < options.mergeGapSeconds)
            merged.back().endSeconds = std::max(merged.back().endSeconds, section.endSeconds);
        else
            merged.push_back(section);
    }

    merged.erase(std::remove_if(merged.begin(), merged.end(),
                                [&](const TimeRange& range) { return range.getLength() < options.minSectionSeconds; }),
                 merged.end());

    return merged;
}

//==============================================================================
StemLevels measureLevels(const juce::AudioBuffer<float>& audio, double sampleRate)
{
    StemLevels levels;

    const int numSamples = audio.getNumSamples();
    const int numChannels = audio.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0)
        return levels;

    levels.peakDb = std::max(StemLevels::silenceDb,
                             static_cast<double>(juce::Decibels::gainToDecibels(
                                 audio.getMagnitude(0, numSamples), static_cast<float>(StemLevels::silenceDb))));

    // Mean square per sample frame (averaged over channels), so blocks can be summed from it.
    std::vector<double> framePower(static_cast<size_t>(numSamples), 0.0);
    for (int channel = 0; channel < numChannels; ++channel)
    {
        const float* samples = audio.getReadPointer(channel);
        for (int i = 0; i < numSamples; ++i)
            framePower[static_cast<size_t>(i)] += static_cast<double>(samples[i]) * static_cast<double>(samples[i]);
    }

    double total = 0.0;
    for (auto& power : framePower)
    {
        power /= static_cast<double>(numChannels);
        total += power;
    }

    const double meanPower = total / static_cast<double>(numSamples);
    levels.rmsDb = powerToDb(meanPower);
    levels.loudnessDb = levels.rmsDb;

    // Gated block loudness, after ITU-R BS.1770 without the K-weighting: 400 ms blocks with 75 % overlap, an absolute
    // gate at -70 dB and a relative gate 10 dB below the mean of the blocks that pass it.
    const int blockSize = sampleRate > 0.0 ? juce::roundToInt(0.4 * sampleRate) : 0;
    const int hop = std::max(1, blockSize / 4);
    if (blockSize <= 0 || blockSize > numSamples)
        return levels;

    std::vector<double> blockPowers;
    for (int start = 0; start + blockSize <= numSamples; start += hop)
    {
        double sum = 0.0;
        for (int i = start; i < start + blockSize; ++i)
            sum += framePower[static_cast<size_t>(i)];
        blockPowers.push_back(sum / static_cast<double>(blockSize));
    }

    const auto gatedMean = [&](double thresholdDb, double& mean)
    {
        double sum = 0.0;
        int count = 0;
        for (const auto power : blockPowers)
            if (powerToDb(power) > thresholdDb)
            {
                sum += power;
                ++count;
            }

        mean = count > 0 ? sum / static_cast<double>(count) : 0.0;
        return count > 0;
    };

    double absoluteMean = 0.0;
    if (!gatedMean(-70.0, absoluteMean))
        return levels;

    double relativeMean = 0.0;
    if (gatedMean(powerToDb(absoluteMean) - 10.0, relativeMean))
        levels.loudnessDb = powerToDb(relativeMean);
    else
        levels.loudnessDb = powerToDb(absoluteMean);

    return levels;
}

//==============================================================================
juce::Result analyseStemQuality(const juce::AudioBuffer<float>& mix, const std::vector<StemInput>& stems,
                                double sampleRate, StemSetQualityReport& report, const StemQualityOptions& options,
                                const std::atomic<bool>* shouldCancel)
{
    report = {};

    if (stems.empty())
        return juce::Result::fail("There are no stems to analyse.");

    if (sampleRate <= 0.0 || mix.getNumChannels() <= 0)
        return juce::Result::fail("The mix has no audio.");

    int numSamples = mix.getNumSamples();
    for (const auto& stem : stems)
    {
        if (stem.audio == nullptr || stem.audio->getNumChannels() <= 0)
            return juce::Result::fail("The stem \"" + stem.name + "\" has no audio.");

        numSamples = std::min(numSamples, stem.audio->getNumSamples());
    }

    if (numSamples <= 0)
        return juce::Result::fail("The stems have no audio.");

    const auto numStems = stems.size();
    const int numChannels = mix.getNumChannels();
    report.stripSeconds = options.stripSeconds > 0.0 ? options.stripSeconds : 1.0;
    const double samplesPerStrip = std::max(1.0, report.stripSeconds * sampleRate);
    const auto numStrips = static_cast<size_t>(
        std::max(1, static_cast<int>(std::ceil(static_cast<double>(numSamples) / samplesPerStrip))));

    const auto stripOf = [&](int sample)
    { return std::min(numStrips - 1, static_cast<size_t>(static_cast<double>(sample) / samplesPerStrip)); };

    // Energies and the null residual, per strip.
    double mixEnergy = 0.0;
    double residualEnergy = 0.0;
    std::vector<double> stemEnergies(numStems, 0.0);
    std::vector<double> mixStripEnergy(numStrips, 0.0);
    std::vector<double> residualStripEnergy(numStrips, 0.0);
    std::vector<const float*> stemSamples(numStems, nullptr);

    for (int channel = 0; channel < numChannels; ++channel)
    {
        for (size_t s = 0; s < numStems; ++s)
        {
            const auto& audio = *stems[s].audio;
            stemSamples[s] = audio.getReadPointer(std::min(channel, audio.getNumChannels() - 1));
        }

        const float* mixSamples = mix.getReadPointer(channel);
        for (int i = 0; i < numSamples; ++i)
        {
            const auto index = static_cast<size_t>(i);
            const auto mixSample = static_cast<double>(mixSamples[i]);
            double residual = mixSample;

            for (size_t s = 0; s < numStems; ++s)
            {
                const auto stemSample = static_cast<double>(stemSamples[s][index]);
                stemEnergies[s] += stemSample * stemSample;
                residual -= stemSample;
            }

            const auto strip = stripOf(i);
            mixEnergy += mixSample * mixSample;
            mixStripEnergy[strip] += mixSample * mixSample;
            residualEnergy += residual * residual;
            residualStripEnergy[strip] += residual * residual;
        }

        if (cancelled(shouldCancel))
            return juce::Result::fail("Stem analysis was cancelled.");
    }

    // Bleed: normalised correlation of the stems' magnitude spectra, block by block.
    MagnitudeSpectrum spectrum(fftOrderFor(options.blockSize));
    const int fftSize = spectrum.getSize();
    const auto numBins = static_cast<size_t>(spectrum.getNumBins());

    std::vector<std::vector<float>> spectra(numStems, std::vector<float>(numBins, 0.0f));
    std::vector<double> norms(numStems, 0.0);
    std::vector<bool> active(numStems, false);
    std::vector<double> blockWorst(numStems, 0.0);
    std::vector<std::vector<double>> pairSum(numStems, std::vector<double>(numStems, 0.0));
    std::vector<std::vector<int>> pairCount(numStems, std::vector<int>(numStems, 0));
    std::vector<std::vector<double>> stripBleedSum(numStems, std::vector<double>(numStrips, 0.0));
    std::vector<std::vector<int>> stripBleedCount(numStems, std::vector<int>(numStrips, 0));

    for (int start = 0; start < numSamples; start += fftSize)
    {
        for (size_t s = 0; s < numStems; ++s)
        {
            const auto power = downmixBlock(*stems[s].audio, start, fftSize, numSamples, spectrum.getData());
            active[s] = powerToDb(power) >= options.activeFloorDb;
            blockWorst[s] = 0.0;
            if (!active[s])
                continue;

            spectrum.transform();
            const float* magnitudes = spectrum.getData();
            double norm = 0.0;
            for (size_t bin = 0; bin < numBins; ++bin)
            {
                spectra[s][bin] = magnitudes[bin];
                norm += static_cast<double>(magnitudes[bin]) * static_cast<double>(magnitudes[bin]);
            }
            norms[s] = std::sqrt(norm);
        }

        for (size_t i = 0; i < numStems; ++i)
            for (size_t j = i + 1; j < numStems; ++j)
            {
                if (!active[i] || !active[j] || norms[i] <= 0.0 || norms[j] <= 0.0)
                    continue;

                double dot = 0.0;
                for (size_t bin = 0; bin < numBins; ++bin)
                    dot += static_cast<double>(spectra[i][bin]) * static_cast<double>(spectra[j][bin]);

                const double correlation = juce::jlimit(0.0, 1.0, dot / (norms[i] * norms[j]));
                pairSum[i][j] += correlation;
                ++pairCount[i][j];
                blockWorst[i] = std::max(blockWorst[i], correlation);
                blockWorst[j] = std::max(blockWorst[j], correlation);
            }

        const auto strip = stripOf(std::min(numSamples - 1, start + fftSize / 2));
        for (size_t s = 0; s < numStems; ++s)
            if (active[s])
            {
                stripBleedSum[s][strip] += blockWorst[s];
                ++stripBleedCount[s][strip];
            }

        if (cancelled(shouldCancel))
            return juce::Result::fail("Stem analysis was cancelled.");
    }

    report.pairwiseBleed.assign(numStems, std::vector<double>(numStems, 0.0));
    for (size_t i = 0; i < numStems; ++i)
    {
        report.pairwiseBleed[i][i] = 1.0;
        for (size_t j = i + 1; j < numStems; ++j)
        {
            const double bleed = pairCount[i][j] > 0 ? pairSum[i][j] / static_cast<double>(pairCount[i][j]) : 0.0;
            report.pairwiseBleed[i][j] = bleed;
            report.pairwiseBleed[j][i] = bleed;
        }
    }

    const auto residualShare = [](double residual, double reference)
    {
        if (reference <= tinyEnergy)
            return residual <= tinyEnergy ? 0.0 : 1.0;

        return juce::jlimit(0.0, 1.0, residual / reference);
    };

    report.nullResidualDb = ratioDb(residualEnergy, mixEnergy);
    report.nullResidualRmsDb =
        powerToDb(residualEnergy / (static_cast<double>(numChannels) * static_cast<double>(numSamples)));

    const double overallShare = residualShare(residualEnergy, mixEnergy);
    std::vector<double> stripShare(numStrips, 0.0);
    for (size_t strip = 0; strip < numStrips; ++strip)
        stripShare[strip] = residualShare(residualStripEnergy[strip], mixStripEnergy[strip]);

    report.confidenceStrip.assign(numStrips, 0.0f);
    report.stems.reserve(numStems);

    for (size_t s = 0; s < numStems; ++s)
    {
        StemQualityReport stemReport;
        stemReport.name = stems[s].name;
        stemReport.role = stems[s].role;
        stemReport.levels = measureLevels(*stems[s].audio, sampleRate);
        stemReport.energyRelativeToMixDb = ratioDb(stemEnergies[s], mixEnergy);

        for (size_t j = 0; j < numStems; ++j)
            if (j != s)
                stemReport.bleedScore = std::max(stemReport.bleedScore, report.pairwiseBleed[s][j]);

        stemReport.confidence = (1.0 - stemReport.bleedScore) * (1.0 - overallShare);

        stemReport.confidenceStrip.resize(numStrips);
        for (size_t strip = 0; strip < numStrips; ++strip)
        {
            const int count = stripBleedCount[s][strip];
            const double bleed = count > 0 ? stripBleedSum[s][strip] / static_cast<double>(count) : 0.0;
            const auto value = static_cast<float>((1.0 - bleed) * (1.0 - stripShare[strip]));
            stemReport.confidenceStrip[strip] = value;
            report.confidenceStrip[strip] += value / static_cast<float>(numStems);
        }

        report.overallBleedScore += stemReport.bleedScore / static_cast<double>(numStems);
        report.stems.push_back(std::move(stemReport));
    }

    report.overallConfidence = 0.0;
    for (const auto& stemReport : report.stems)
        report.overallConfidence += stemReport.confidence / static_cast<double>(numStems);

    return juce::Result::ok();
}

//==============================================================================
StemAnalysisMixes buildStemAnalysisMixes(const std::vector<StemInput>& stems)
{
    StemAnalysisMixes mixes;

    int numChannels = 0;
    int numSamples = 0;
    bool hasRhythm = false;
    bool hasNonVocal = false;
    bool hasNonDrums = false;

    for (const auto& stem : stems)
    {
        if (stem.audio == nullptr || stem.audio->getNumChannels() <= 0)
            continue;

        numChannels = std::max(numChannels, stem.audio->getNumChannels());
        numSamples = std::max(numSamples, stem.audio->getNumSamples());
        hasRhythm = hasRhythm || isRhythmRole(stem.role);
        hasNonVocal = hasNonVocal || stem.role != StemRole::vocals;
        hasNonDrums = hasNonDrums || stem.role != StemRole::drums;
    }

    if (numChannels <= 0 || numSamples <= 0)
        return mixes;

    mixes.rhythm.setSize(numChannels, numSamples);
    mixes.rhythm.clear();
    mixes.harmonic.setSize(numChannels, numSamples);
    mixes.harmonic.clear();

    for (const auto& stem : stems)
    {
        if (stem.audio == nullptr || stem.audio->getNumChannels() <= 0)
            continue;

        // Rhythm: drums and bass; without them everything but the vocals; failing that everything.
        const bool inRhythm = hasRhythm ? isRhythmRole(stem.role) : (!hasNonVocal || stem.role != StemRole::vocals);
        const bool inHarmonic = !hasNonDrums || stem.role != StemRole::drums;

        if (inRhythm)
            addStem(mixes.rhythm, *stem.audio);

        if (inHarmonic)
            addStem(mixes.harmonic, *stem.audio);
    }

    return mixes;
}

juce::Result analyseTrackFromStems(const std::vector<StemInput>& stems, double sampleRate,
                                   const AnalysisOptions& options, TrackAnalysis& result,
                                   const std::atomic<bool>* shouldCancel, const ProgressCallback& onProgress)
{
    result = {};

    const auto mixes = buildStemAnalysisMixes(stems);
    if (mixes.rhythm.getNumSamples() <= 0)
        return juce::Result::fail("There are no stems to analyse.");

    const float rhythmShare = options.detectKey ? 0.5f : 1.0f;
    ProgressCallback rhythmProgress;
    ProgressCallback harmonicProgress;
    if (onProgress)
    {
        rhythmProgress = [&onProgress, rhythmShare](float progress) { onProgress(progress * rhythmShare); };
        harmonicProgress = [&onProgress, rhythmShare](float progress)
        { onProgress(rhythmShare + progress * (1.0f - rhythmShare)); };
    }

    auto rhythmOptions = options;
    rhythmOptions.detectKey = false;

    const auto rhythmResult =
        analyseTrack(mixes.rhythm, sampleRate, rhythmOptions, result, shouldCancel, rhythmProgress);
    if (rhythmResult.failed())
        return rhythmResult;

    result.key.reset();
    result.keyConfidence = 0.0;

    if (options.detectKey)
    {
        TrackAnalysis harmonic;
        const auto harmonicResult =
            analyseTrack(mixes.harmonic, sampleRate, options, harmonic, shouldCancel, harmonicProgress);

        if (cancelled(shouldCancel))
            return harmonicResult.failed() ? harmonicResult : juce::Result::fail("Analysis was cancelled.");

        // A harmonic mix without tonal content (or too quiet to analyse) just leaves the key empty.
        if (harmonicResult.wasOk())
        {
            result.key = harmonic.key;
            result.keyConfidence = harmonic.keyConfidence;
        }
    }

    if (onProgress)
        onProgress(1.0f);

    return juce::Result::ok();
}

//==============================================================================
juce::Result analyseStems(const juce::AudioBuffer<float>& mix, const std::vector<StemInput>& stems, double sampleRate,
                          StemAnalysis& result, const std::atomic<bool>* shouldCancel)
{
    result = {};

    for (const auto& stem : stems)
        if (stem.role == StemRole::vocals && stem.audio != nullptr)
        {
            result.vocalSections = findVocalSections(*stem.audio, sampleRate);
            break;
        }

    if (cancelled(shouldCancel))
        return juce::Result::fail("Stem analysis was cancelled.");

    return analyseStemQuality(mix, stems, sampleRate, result.quality, {}, shouldCancel);
}

} // namespace gedit::dsp::analysis
