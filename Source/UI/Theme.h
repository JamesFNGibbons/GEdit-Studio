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

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** GEdit Studio's palette and type. Dense, flat and dark, in the spirit of a DAW arrangement view.
    Everything visual should pull from here rather than hard-coding colours. */
namespace gedit::ui::theme
{

// Surfaces, darkest to lightest.
inline const juce::Colour background{0xff16181c};  // window / gaps between panels
inline const juce::Colour panel{0xff23262b};       // panel bodies
inline const juce::Colour panelRaised{0xff2d3137}; // headers, control bar, track header
inline const juce::Colour control{0xff3a3f46};     // button / field fill
inline const juce::Colour controlHover{0xff464c55};
inline const juce::Colour outline{0xff0f1013}; // 1px separators between panels

// Arrangement lanes.
inline const juce::Colour laneBackground{0xff1d2024};
inline const juce::Colour laneBackgroundAlt{0xff202328}; // alternate bars
inline const juce::Colour gridBar{0x50ffffff};
inline const juce::Colour gridBeat{0x1effffff};
inline const juce::Colour gridSub{0x0dffffff};

// Text.
inline const juce::Colour text{0xffd9dde3};
inline const juce::Colour textDim{0xff8b929c};
inline const juce::Colour textOnAccent{0xff111214};

// Accents.
inline const juce::Colour accent{0xffffa53d}; // active toggles, selection outline, focus
inline const juce::Colour play{0xff6fdc8c};   // play button when running
inline const juce::Colour record{0xffff5a5a};
inline const juce::Colour loop{0xffffa53d};      // loop brace when on
inline const juce::Colour loopOff{0xff6b7079};   // loop brace when off
inline const juce::Colour selection{0x40a9c8ff}; // time selection overlay
inline const juce::Colour playhead{0xffffffff};
inline const juce::Colour insertMarker{0xffffa53d};
inline const juce::Colour trackOn{0xfff2c94c}; // track activator (not muted), like Ableton's yellow
inline const juce::Colour solo{0xff5aa9ff};    // solo button when on
inline const juce::Colour meterLow{0xff6fdc8c};
inline const juce::Colour meterMid{0xfff2d35e};
inline const juce::Colour meterHigh{0xffff5a5a};

// Clip fades (arrangement): the part of the waveform a fade turns down is shaded, the curve drawn
// over it, and a small square handle sits at the top of each fade (hover or selected clips).
inline const juce::Colour fadeShade{0x59000000};
inline const juce::Colour fadeCurve{0xe6ffffff};
inline const juce::Colour fadeHandle{0xffffffff};
inline const juce::Colour fadeHandleOutline{0xff111214};
constexpr float fadeHandleSize = 7.0f;   // the square handle's side, px
constexpr float fadeHandleGrabPx = 6.0f; // how near the pointer must be to grab a handle
constexpr float fadeCurveThickness = 1.2f;

// Overview strip: a Serato-style waveform of the whole mix. Each column is the additive blend of
// its band energies, so kicks and bass read red, mids and vocals green (yellow with bass), hats and
// highs blue (cyan with mids) and full-spectrum hits near white, on a near-black background.
inline const juce::Colour overviewBackground{0xff060708};
inline const juce::Colour overviewLow{0xffff1e0a};  // bass and kicks
inline const juce::Colour overviewMid{0xff28ff1e};  // mids and vocals
inline const juce::Colour overviewHigh{0xff1e5aff}; // hats and highs
constexpr float overviewPeakBrightness = 0.45f;     // peaks drawn around the brighter RMS body
constexpr float overviewRightLineBrightness = 0.8f; // deep zoom: the right channel's line, under the left
inline const juce::Colour overviewCentreLine{0x30ffffff};
inline const juce::Colour overviewGridBeat{0x16ffffff};
// The first beat of every bar is red so downbeats stand out against the waveform: brighter every
// 4 bars, brightest on 8- and 16-bar phrases, and thicker every 16 bars.
inline const juce::Colour overviewGridBar{0x80ff2a2a};
inline const juce::Colour overviewGridPhrase4{0xb0ff2a2a};
inline const juce::Colour overviewGridPhrase8{0xe0ff2a2a};
inline const juce::Colour overviewGridPhrase16{0xffff2a2a};
inline const juce::Colour overviewGridLabel{0xa0d9dde3};
inline const juce::Colour overviewViewBox{0xd0ffffff};     // outline of the part shown in the arrangement
inline const juce::Colour overviewViewBoxFill{0x14ffffff}; // and its fill
inline const juce::Colour overviewEmptyText{0xff6b7079};
// Band weights for the colour blend (on each band's RMS), tuned on house tracks so kicks read
// red/orange, hi-hats blue and vocals green; contrast > 1 makes the dominant band purer.
constexpr float overviewLowWeight = 1.0f;
constexpr float overviewMidWeight = 0.8f;
constexpr float overviewHighWeight = 1.2f;
constexpr float overviewColourContrast = 2.5f;

// Metrics.
constexpr int controlBarHeight = 34;
constexpr int statusBarHeight = 22;
constexpr int panelHeaderHeight = 22;
constexpr int rulerHeight = 22;
constexpr int clipTitleHeight = 15;
constexpr int trackHeaderWidth = 150;
constexpr int defaultTrackHeight = 84; // a new track's lane height when there are several
constexpr int minTrackHeight = 40;
constexpr int mixerStripWidth = 78;
constexpr int panelGap = 2;
constexpr float overviewPhrase16LineWidth = 2.0f;
constexpr int overviewHeight = 72;       // tall enough for the header's times row
constexpr int overviewHeaderPadding = 4; // the overview's header box above the track headers
constexpr int overviewHeaderRow = 20;
constexpr float overviewTimeFontHeight = 12.5f; // played / left times in the overview header
constexpr int overviewTimeRow = 16;             // their row under "Mix"
constexpr int overviewTimeRefreshHz = 15;
constexpr float cornerRadius = 2.0f;

// --- Mixer strip metering ------------------------------------------------------------------------
// The channel strips' dB scale, stereo meter, clip lights and peak readout (UI/Mixer/ChannelMeter).
// The meter fill is a gradient through meterLow (green), meterMid (yellow, from about -12 dB) and
// meterHigh (red, from about -3 dB), at the dB values in UI/Mixer/MeterScale.h.
inline const juce::Colour mixerMeterBed{0xff0b0c0e};      // unlit part of a meter bar
inline const juce::Colour mixerMeterPeakHold{0xffeef1f5}; // the falling peak-hold line
inline const juce::Colour mixerClipOn{0xffff3b3b};        // clip light, lit
inline const juce::Colour mixerClipOff{0xff3a1d1f};       // clip light, dark
inline const juce::Colour mixerScaleTick{0xff6b7079};     // dB scale tick marks
inline const juce::Colour mixerScaleText{0xff8b929c};     // dB scale labels
inline const juce::Colour mixerScaleZero{0xffd9dde3};     // the 0 dB mark and label, emphasised
inline const juce::Colour mixerReadoutBackground{0xff111214};
inline const juce::Colour mixerReadoutText{0xffd9dde3};
inline const juce::Colour mixerReadoutSilent{0xff6b7079}; // "-inf"
inline const juce::Colour mixerReadoutOver{0xffff3b3b};   // a peak over 0 dBFS
constexpr float mixerScaleFontHeight = 9.5f;
constexpr float mixerReadoutFontHeight = 10.5f;
constexpr int mixerScaleWidth = 24;   // label column between the fader and the meter
constexpr int mixerMeterBarWidth = 5; // each of the L and R bars
constexpr int mixerClipHeight = 4;
constexpr int mixerReadoutHeight = 14;

// --- Sections ------------------------------------------------------------------------------------
// The section switcher in the control bar (UI/Sections/SectionSwitcher) and the "coming soon" panels
// shown for sections that aren't built yet (UI/Sections/ComingSoonPanel).
inline const juce::Colour sectionSwitcherTrough{0xff1b1d21}; // behind the segments
inline const juce::Colour comingSoonBackground{0xff1a1c20};
inline const juce::Colour comingSoonWave{0x0cffffff};  // the faint waveform behind the text
inline const juce::Colour comingSoonBadge{0x26ffa53d}; // "Coming soon" pill fill (accent, faint)
constexpr int sectionSegmentWidth = 54;                // one segment of the full switcher
constexpr int sectionSwitcherCompactWidth = 86;        // the menu button used when space is short
constexpr float sectionSwitcherFontHeight = 11.5f;
constexpr float comingSoonTitleHeight = 30.0f;
constexpr float comingSoonTextHeight = 14.0f;
constexpr float comingSoonBadgeHeight = 10.5f;
constexpr int comingSoonButtonWidth = 136;
constexpr int comingSoonButtonHeight = 26;

// --- Settings window -----------------------------------------------------------------------------
// UI/Settings/SettingsWindow: a sidebar of pages on the left, the selected page on the right.
inline const juce::Colour stemsBackground{0xff1a1c20};
inline const juce::Colour stemsCard{0xff23262b};        // the source card and option groups
inline const juce::Colour stemsCardOutline{0xff30343a}; // their 1px border
inline const juce::Colour stemsError{0xffff6b5e};       // the status line when something failed
constexpr int stemsPanelWidth = 520;                    // the column of controls, centred
constexpr int stemsPadding = 16;
constexpr int stemsSourceCardHeight = 64;
constexpr int stemsRowHeight = 28;      // a quality segment or a stem checkbox
constexpr int stemsSeparateHeight = 40; // the Separate button
constexpr int stemsProgressHeight = 14;
constexpr int stemsCancelWidth = 84;
constexpr float stemsTitleHeight = 24.0f;
constexpr float stemsLabelHeight = 10.5f; // the small capitals over each group
constexpr float stemsTextHeight = 13.0f;
constexpr float stemsHintHeight = 11.5f;

inline const juce::Colour settingsSidebar{0xff1b1d21};
inline const juce::Colour settingsSidebarHover{0x0fffffff};
inline const juce::Colour settingsSidebarSelected{0x26ffa53d}; // accent, faint
constexpr int settingsWindowWidth = 720;
constexpr int settingsWindowHeight = 520;
constexpr int settingsWindowMinWidth = 560;
constexpr int settingsWindowMinHeight = 380;
constexpr int settingsSidebarWidth = 170;
constexpr int settingsSidebarItemHeight = 32;
constexpr int settingsPadding = 18;   // around the page and between its groups
constexpr int settingsRowHeight = 26; // one labelled control
constexpr int settingsRowGap = 10;
constexpr int settingsLabelWidth = 210;      // the label column on a page
constexpr int settingsControlWidth = 220;    // combo boxes on a page
constexpr float settingsTitleHeight = 20.0f; // the page heading
constexpr float settingsTextHeight = 13.0f;
constexpr float settingsHintHeight = 11.5f; // the dim explanation under a control
constexpr float settingsIconSize = 15.0f;

// --- Musical key ---------------------------------------------------------------------------------
// The key chip (UI/Widgets/KeyChip) in the clip detail and the track headers. Each Camelot number
// has its own hue going round the wheel, as on DJ software, so compatible keys look alike.
constexpr float keyChipFontHeight = 11.0f;
constexpr int keyChipHeight = 15;
constexpr int keyChipPadding = 5;        // text inset from the chip's sides
constexpr int keyChipDotSize = 6;        // the Camelot-coloured dot before the text
constexpr float keyChipDimAlpha = 0.45f; // a low-confidence key is drawn this faint

/** The colour of Camelot number 1..12 (1A/1B share it). */
inline juce::Colour camelotColour(int camelotNumber)
{
    const auto step = static_cast<float>((juce::jlimit(1, 12, camelotNumber) - 1) % 12);
    return juce::Colour::fromHSV(step / 12.0f, 0.55f, 0.9f, 1.0f);
}

inline juce::Font font(float height = 13.0f, bool bold = false)
{
    return juce::Font(juce::FontOptions(height, bold ? juce::Font::bold : juce::Font::plain));
}

inline juce::Font monoFont(float height = 12.0f)
{
    return juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), height, juce::Font::plain));
}

} // namespace gedit::ui::theme
