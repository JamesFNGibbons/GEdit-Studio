/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
 * Modified: 2026-12-08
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

#include "Engine/Mastering/EqResponse.h"

#include "Engine/Mastering/MasteringDevices.h"

#include <cmath>
#include <complex>

namespace gedit::engine::mastering
{

EqShape eqShapeFromText(const juce::String& text)
{
    const auto t = text.toLowerCase();
    const auto has = [&t](const char* word) { return t.contains(word); };
    if (has("shelf"))
        return has("high") || has("hi ") ? EqShape::highShelf : EqShape::lowShelf;
    if ((has("low") && has("cut")) || (has("high") && has("pass")) || has("hpf"))
        return EqShape::lowCut;
    if ((has("high") && has("cut")) || (has("low") && has("pass")) || has("lpf"))
        return EqShape::highCut;
    if (has("notch"))
        return EqShape::notch;
    return EqShape::peak;
}

std::vector<EqBand> readEqBands(const dsp::Effect& eq)
{
    std::vector<EqBand> bands;
    const auto count = countEqBands(eq);
    for (int b = 1; b <= count; ++b)
    {
        const auto* frequency = findEqBand(eq, b, EqField::frequency);
        if (frequency == nullptr)
            continue;

        EqBand band;
        band.frequencyHz = frequency->getValue();
        if (const auto* gain = findEqBand(eq, b, EqField::gain))
            band.gainDb = gain->getValue();
        if (const auto* q = findEqBand(eq, b, EqField::q))
            band.q = juce::jmax(0.05f, q->getValue());
        if (const auto* enabled = findEqBand(eq, b, EqField::enabled))
            band.enabled = enabled->getValue() > 0.5f;
        if (const auto* type = findEqBand(eq, b, EqField::type))
            band.shape = eqShapeFromText(type->getText());
        else if (count >= 3 && b == 1)
            band.shape = EqShape::lowShelf;
        else if (count >= 3 && b == count)
            band.shape = EqShape::highShelf;
        bands.push_back(band);
    }
    return bands;
}

float bandResponseDb(const EqBand& band, double frequencyHz, double sampleRate) noexcept
{
    if (!band.enabled || sampleRate <= 0.0 || band.frequencyHz <= 0.0f)
        return 0.0f;

    // RBJ Audio EQ Cookbook coefficients.
    const auto f0 = juce::jmin(static_cast<double>(band.frequencyHz), sampleRate * 0.49);
    const auto w0 = juce::MathConstants<double>::twoPi * f0 / sampleRate;
    const auto cosW = std::cos(w0);
    const auto alpha = std::sin(w0) / (2.0 * juce::jmax(0.05, static_cast<double>(band.q)));
    const auto a = std::pow(10.0, static_cast<double>(band.gainDb) / 40.0);
    const auto rootA = std::sqrt(a);

    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a0 = 1.0, a1 = 0.0, a2 = 0.0;
    switch (band.shape)
    {
        case EqShape::peak:
            b0 = 1.0 + alpha * a;
            b1 = -2.0 * cosW;
            b2 = 1.0 - alpha * a;
            a0 = 1.0 + alpha / a;
            a1 = -2.0 * cosW;
            a2 = 1.0 - alpha / a;
            break;
        case EqShape::lowShelf:
            b0 = a * ((a + 1.0) - (a - 1.0) * cosW + 2.0 * rootA * alpha);
            b1 = 2.0 * a * ((a - 1.0) - (a + 1.0) * cosW);
            b2 = a * ((a + 1.0) - (a - 1.0) * cosW - 2.0 * rootA * alpha);
            a0 = (a + 1.0) + (a - 1.0) * cosW + 2.0 * rootA * alpha;
            a1 = -2.0 * ((a - 1.0) + (a + 1.0) * cosW);
            a2 = (a + 1.0) + (a - 1.0) * cosW - 2.0 * rootA * alpha;
            break;
        case EqShape::highShelf:
            b0 = a * ((a + 1.0) + (a - 1.0) * cosW + 2.0 * rootA * alpha);
            b1 = -2.0 * a * ((a - 1.0) + (a + 1.0) * cosW);
            b2 = a * ((a + 1.0) + (a - 1.0) * cosW - 2.0 * rootA * alpha);
            a0 = (a + 1.0) - (a - 1.0) * cosW + 2.0 * rootA * alpha;
            a1 = 2.0 * ((a - 1.0) - (a + 1.0) * cosW);
            a2 = (a + 1.0) - (a - 1.0) * cosW - 2.0 * rootA * alpha;
            break;
        case EqShape::lowCut:
            b0 = (1.0 + cosW) / 2.0;
            b1 = -(1.0 + cosW);
            b2 = (1.0 + cosW) / 2.0;
            a0 = 1.0 + alpha;
            a1 = -2.0 * cosW;
            a2 = 1.0 - alpha;
            break;
        case EqShape::highCut:
            b0 = (1.0 - cosW) / 2.0;
            b1 = 1.0 - cosW;
            b2 = (1.0 - cosW) / 2.0;
            a0 = 1.0 + alpha;
            a1 = -2.0 * cosW;
            a2 = 1.0 - alpha;
            break;
        case EqShape::notch:
            b0 = 1.0;
            b1 = -2.0 * cosW;
            b2 = 1.0;
            a0 = 1.0 + alpha;
            a1 = -2.0 * cosW;
            a2 = 1.0 - alpha;
            break;
    }

    // |H(e^jw)| = |b0 + b1 z^-1 + b2 z^-2| / |a0 + a1 z^-1 + a2 z^-2|
    const auto w = juce::MathConstants<double>::twoPi * juce::jlimit(1.0, sampleRate * 0.5, frequencyHz) / sampleRate;
    const auto z1 = std::polar(1.0, -w);
    const auto z2 = z1 * z1;
    const auto numerator = b0 + b1 * z1 + b2 * z2;
    const auto denominator = a0 + a1 * z1 + a2 * z2;
    const auto magnitude = std::abs(numerator) / juce::jmax(1.0e-12, std::abs(denominator));
    return static_cast<float>(20.0 * std::log10(juce::jmax(1.0e-6, magnitude)));
}

float eqResponseDb(const std::vector<EqBand>& bands, double frequencyHz, double sampleRate) noexcept
{
    float total = 0.0f;
    for (const auto& band : bands)
        total += bandResponseDb(band, frequencyHz, sampleRate);
    return total;
}

} // namespace gedit::engine::mastering
