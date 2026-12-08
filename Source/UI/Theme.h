/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

// Warp markers (issue #34): small yellow handles on the sample editor's waveform top edge, as in
// Ableton, with a faint line down through the audio; the detected transients and beats are drawn
// fainter still as guides for placing them. On arrangement clips they are tiny ticks.
inline const juce::Colour warpMarker{0xfff2d35e};
inline const juce::Colour warpMarkerActive{0xffffe896}; // hovered or being dragged
inline const juce::Colour warpMarkerLine{0x66f2d35e};
inline const juce::Colour warpTransient{0x26ffffff};
inline const juce::Colour warpBeatGuide{0x55f2d35e};
inline const juce::Colour warpClipTick{0x99f2d35e};
constexpr float warpMarkerHandleWidth = 9.0f;  // px
constexpr float warpMarkerHandleHeight = 8.0f; // px
constexpr float warpMarkerGrabPx = 5.0f;       // how near the pointer must be to grab a marker
constexpr float warpTransientSnapPx = 6.0f;    // a new marker within this of a transient lands on it
constexpr int warpMarkerStripHeight = 12;      // the band at the top of the waveform holding the handles
constexpr float warpClipTickHeight = 4.0f;     // px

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
// A background task's progress in the status bar (e.g. a stem separation): its label, then a bar.
constexpr int statusProgressLabelWidth = 260;
constexpr int statusProgressBarWidth = 120;
constexpr int statusProgressBarHeight = 6;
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
// Live stem previews under the progress bar while a separation runs: one row per stem with its
// colour chip, name, a waveform that fills in left to right, and a play button to audition it.
inline const juce::Colour stemsPreviewBed{0xff131518};      // the waveform's background
inline const juce::Colour stemsPreviewPending{0x12ffffff};  // the part not separated yet
inline const juce::Colour stemsPreviewEdge{0xccffffff};     // the "generating" edge
inline const juce::Colour stemsPreviewEdgeGlow{0x33ffffff}; // the soft band behind it
inline const juce::Colour stemsPreviewPlayhead{0xffffffff}; // where an audition is
inline const juce::Colour stemsPreviewCentreLine{0x1effffff};
constexpr int stemsPreviewRowHeight = 30;
constexpr int stemsPreviewRowGap = 4;
constexpr int stemsPreviewChipWidth = 4;
constexpr int stemsPreviewNameWidth = 86;
constexpr int stemsPreviewButtonSize = 22;
constexpr int stemsPreviewTopGap = 12; // between the progress bar and the first row
constexpr int stemsPreviewFps = 24;    // repaints while a separation runs or an audition plays
constexpr float stemsPreviewEdgeWidth = 1.5f;
constexpr float stemsPreviewWaveAlpha = 0.85f; // the separated part's waveform, in the stem's colour
// The "Draft" / "Refining (2 of 3)" tag over a row whose waveform is still a draft (Ultra).
inline const juce::Colour stemsPreviewTagBack{0xd0131518};
constexpr float stemsPreviewTagTextHeight = 10.5f;
constexpr int stemsPreviewTagPadding = 5; // around the tag's text, and from the waveform's corner
constexpr int stemsPreviewTagHeight = 14;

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

// --- Stems setup wizard -------------------------------------------------------------------------
// UI/Stems/StemsSetupWizard: the first-run flow that downloads the separation models. Centred
// cards on a dark backdrop, a step indicator at the top, progress rings for the downloads.
inline const juce::Colour wizardBackground{0xff17191d};
inline const juce::Colour wizardGlow{0x14ffa53d}; // a soft accent glow behind the illustration
inline const juce::Colour card{0xff202328};       // quality cards, the download list
inline const juce::Colour cardHover{0xff262a30};
inline const juce::Colour cardOutline{0xff30353c};
inline const juce::Colour cardDivider{0xff2a2e34};
inline const juce::Colour stepTodo{0xff3a3f46};      // step indicator: steps still to come
inline const juce::Colour progressTrack{0x1affffff}; // the unfilled part of a ring or bar
inline const juce::Colour success{0xff6fdc8c};       // installed, done
inline const juce::Colour danger{0xffff5a5a};        // errors, destructive actions
inline const juce::Colour dangerFaint{0x26ff5a5a};
inline const juce::Colour illustrationMix{0xffc9ced6}; // the full mix before it splits
// Stem colours, shared by everything that shows stems.
inline const juce::Colour stemVocals{0xff5ec8f2};
inline const juce::Colour stemDrums{0xffffa53d};
inline const juce::Colour stemBass{0xffb18cff};
inline const juce::Colour stemOther{0xff6fdc8c};
inline const juce::Colour stemGuitar{0xffff7a8a};
inline const juce::Colour stemPiano{0xfff2d35e};
inline const juce::Colour stemInstrumental{0xffc9ced6};
constexpr int wizardMaxWidth = 640; // the content column
constexpr int wizardPadding = 28;
constexpr int wizardStepperHeight = 22;
constexpr int wizardButtonHeight = 32;
constexpr int wizardButtonWidth = 120;
constexpr int wizardPrimaryButtonWidth = 196;
constexpr int wizardButtonGap = 10;
constexpr int wizardCardHeight = 214;
constexpr int wizardCardGap = 16;
constexpr int wizardCardsMaxWidth = 760; // the three quality cards, wider than the column
constexpr int wizardModelRowHeight = 50;
constexpr int wizardIllustrationHeight = 150;
constexpr float wizardTitleHeight = 26.0f;
constexpr float wizardTextHeight = 14.0f;
constexpr float wizardSmallHeight = 11.5f;
constexpr float wizardLabelHeight = 10.0f; // small caps labels ("DOWNLOAD")
constexpr float cardRadius = 8.0f;
constexpr float progressRingSize = 104.0f;
constexpr float progressRingThickness = 7.0f;
constexpr float progressRingSmallSize = 24.0f;
constexpr float progressRingSmallThickness = 2.5f;

// --- Settings > Models ---------------------------------------------------------------------------
// UI/Settings/ModelsSettingsPage: the models folder, the disk they use and a row per model.
constexpr int modelsRowHeight = 50;
constexpr int modelsDiskBarHeight = 8;
constexpr int modelsButtonWidth = 86;
constexpr int modelsButtonHeight = 24;
constexpr int modelsStatusWidth = 92;
constexpr int modelsRetestWidth = 70;            // "Re-test", left of a row's Delete
constexpr int modelsAccelerationHintHeight = 34; // the two-line hint under the Acceleration row

// --- Bottom panel tabs ---------------------------------------------------------------------------
// The bar over the Studio's bottom panel that switches its view ("Clip | Restore"; UI/Detail/DetailTabBar).
constexpr int detailTabHeight = 20;
constexpr int detailTabWidth = 70;
constexpr float detailTabFontHeight = 11.0f;

// --- Restore -------------------------------------------------------------------------------------
// The Restore view in the Studio's bottom panel (UI/Restore/RestoreView): a row of compact cards in
// the spirit of Ableton's devices (assessment, mode, one per module, A/B preview, apply); the
// problem-region markers on clip waveforms; the "R" badge on clips playing restored audio; and the
// Restore section's overview of every track (UI/Restore/RestoreOverviewPanel).
inline const juce::Colour restoreBackground{0xff1d2024};
inline const juce::Colour restoreCard{0xff262a30};
inline const juce::Colour restoreCardHeader{0xff2e3238};
inline const juce::Colour restoreCardOutline{0xff363b42};
inline const juce::Colour restoreCardOff{0xff212429}; // a module card that is switched off
inline const juce::Colour restoreScoreGood{0xff6fdc8c};
inline const juce::Colour restoreScoreFair{0xfff2d35e};
inline const juce::Colour restoreScorePoor{0xffff6b5e};
inline const juce::Colour restoreSeverityInfo{0xff6b7079};
inline const juce::Colour restoreRingTrack{0x1effffff};
inline const juce::Colour restoreBadge{0x2bffa53d};     // a module's "found" badge
inline const juce::Colour restoreBadgeText{0xffffc27a}; // and its text
inline const juce::Colour restoreKnobTrack{0xff3a3f46};
inline const juce::Colour restoreMarker{0xd0ff7a5e};        // a problem region's tick on a waveform
inline const juce::Colour restoreMarkerFill{0x16ff7a5e};    // its faint band over the waveform
inline const juce::Colour restoreRestoredBadge{0xff6fdc8c}; // the "R" on clips playing restored audio
constexpr int restoreCardGap = 6;
constexpr int restoreCardPadding = 7;
constexpr int restoreCardHeaderHeight = 18;
constexpr int restoreAssessmentWidth = 256;
constexpr int restoreModeWidth = 190;
constexpr int restoreModuleWidth = 96;
constexpr int restorePreviewWidth = 214;
constexpr int restoreApplyWidth = 176;
constexpr int restoreKnobSize = 42;
constexpr int restoreChipHeight = 18;
constexpr int restoreChipGap = 4;
constexpr int restoreButtonHeight = 22;
constexpr int restoreBadgeHeight = 15;
constexpr int restoreFindingHeight = 13;
constexpr float restoreRingSize = 52.0f;
constexpr float restoreRingThickness = 5.0f;
constexpr float restoreSeverityDotSize = 6.0f;
constexpr float restoreLabelHeight = 10.0f; // small capitals in card headers
constexpr float restoreTextHeight = 11.5f;
constexpr float restoreSmallHeight = 10.0f;
constexpr float restoreScoreHeight = 16.0f;
constexpr int restoreMarkerHeight = 3;       // the tick strip along the bottom of a clip's waveform
constexpr int restoreMarkerHitPx = 9;        // how near the bottom of the waveform a click picks a marker
constexpr int restoreRestoredBadgeSize = 11; // the "R" badge in a clip's title
constexpr int restoreOverviewWidth = 760;    // the Restore section's column
constexpr int restoreOverviewRowHeight = 42;
constexpr float restoreOverviewTitleHeight = 24.0f;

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

// --- Device view ---------------------------------------------------------------------------------
// UI/Devices: the bottom panel's device chain (Ableton's Device View): a collapsible browser of audio
// effects on the left, then one card per device in signal order, a drop slot at the end and, for the
// master, a loudness meter on the right edge.
inline const juce::Colour deviceViewBackground{0xff1a1c20};
inline const juce::Colour deviceCard{0xff262a30};
inline const juce::Colour deviceCardOff{0xff1f2226};   // a switched-off device's body
inline const juce::Colour deviceCardTitle{0xff31363d}; // the title bar
inline const juce::Colour deviceCardOutline{0xff383d45};
inline const juce::Colour deviceCardSelected{0xffffa53d}; // outline of the card being dragged
inline const juce::Colour devicePowerOn{0xffffa53d};
inline const juce::Colour devicePowerOff{0xff4a5059};
inline const juce::Colour deviceDropMarker{0xffffa53d}; // where a dragged device will land
inline const juce::Colour deviceDropSlot{0x10ffffff};   // the "drop a device here" slot
inline const juce::Colour deviceKnobTrack{0xff15171a};
inline const juce::Colour deviceKnobValue{0xffffa53d};
inline const juce::Colour deviceUnavailable{0xff8b929c}; // text on a card whose effect isn't in this build
inline const juce::Colour eqCurveBackground{0xff131518};
inline const juce::Colour eqCurveGrid{0x14ffffff};
inline const juce::Colour eqCurveZero{0x30ffffff};
inline const juce::Colour eqCurveLine{0xffffa53d};
inline const juce::Colour eqCurveFill{0x26ffa53d};
inline const juce::Colour eqCurveBandDot{0xffeef1f5};
inline const juce::Colour trackDevicesBadge{0xffffa53d}; // the "FX" mark on a track header with devices
constexpr int deviceViewHeaderHeight = 22;
/** The device view's height in the bottom panel by default, and the least it can be dragged to. */
constexpr int deviceViewPreferredHeight = 240;
constexpr int deviceViewMinimumHeight = 170;
constexpr int deviceBrowserWidth = 170;
constexpr int deviceBrowserCollapsedWidth = 22;
constexpr int deviceBrowserRowHeight = 22;
constexpr int deviceCardMinWidth = 150;
constexpr int deviceCardMaxWidth = 340;
constexpr int deviceCardTitleHeight = 20;
constexpr int deviceCardGap = 6;
constexpr int deviceCardPadding = 6;
constexpr int deviceKnobSize = 44; // a knob and its label
constexpr int deviceKnobLabelHeight = 13;
constexpr int deviceControlColumnWidth = 58;
constexpr int deviceToggleHeight = 20;
constexpr int deviceChoiceHeight = 20;
constexpr int deviceEqCurveHeight = 78;
constexpr int deviceEqCardWidth = 300;
constexpr int deviceDropSlotWidth = 110;
constexpr int deviceMeterWidth = 132; // the master loudness meter on the chain's right edge
constexpr float deviceTitleFontHeight = 11.5f;
constexpr float deviceLabelFontHeight = 10.0f;
constexpr float deviceDropMarkerWidth = 3.0f;

// --- Master waveform ------------------------------------------------------------------------------
// UI/Master/MasterWaveform: a DJ-style waveform of the original or mastered mix (true peaks, an RMS
// body inside them), a gain-reduction lane and an overview strip. Original is blue and Mastered orange,
// like the A/B switch.
inline const juce::Colour masterWaveBed{0xff0b0c0e};
inline const juce::Colour masterWaveOriginalPeak{0xff2f7fa6};
inline const juce::Colour masterWaveOriginalRms{0xff9adcf8};
inline const juce::Colour masterWaveMasteredPeak{0xffb8692a};
inline const juce::Colour masterWaveMasteredRms{0xffffc788};
inline const juce::Colour masterWaveGhost{0x55c9ced6};     // the original behind the mastered (overlay)
inline const juce::Colour masterWaveOver{0xffff3b3b};      // samples at or above the ceiling
inline const juce::Colour masterWaveCentre{0x26ffffff};    // the zero line
inline const juce::Colour masterWaveFullScale{0x50ffffff}; // 0 dBFS
inline const juce::Colour masterWaveCeiling{0xc0ffa53d};   // the limiter's ceiling
inline const juce::Colour masterWavePlayhead{0xffffffff};
inline const juce::Colour masterWaveGrBed{0xff111316};
inline const juce::Colour masterWaveGrHeavy{0x40ff5a5a}; // behind columns with more than the heavy GR
inline const juce::Colour masterWaveBadge{0x30ff5a5a};
inline const juce::Colour masterWaveBadgeText{0xffff7a7a};
constexpr int masterWaveToolbarHeight = 22;
constexpr int masterWaveGrLaneHeight = 26;
constexpr int masterWaveOverviewHeight = 26;
constexpr int masterWaveMinHeight = 150; // below this the waveform is not shown
constexpr int masterWaveMaxBucketPx = 8; // deepest zoom: one 64-sample bucket this many pixels wide
constexpr int masterWavePlayheadHz = 30;
constexpr int masterWaveDebounceMs = 600;    // re-render this long after the last change
constexpr float masterWaveGrScaleDb = 12.0f; // the gain-reduction lane's full height
constexpr float masterWaveHeavyGrDb = 3.0f;  // shaded above this
constexpr float masterWaveFontHeight = 11.0f;
// The calibrated amplitude ruler on the left (the scale itself is UI/Master/WaveformScale).
inline const juce::Colour masterWaveGrid{0x16ffffff}; // the -6 dBFS line
inline const juce::Colour masterWaveRulerBed{0xff0e0f12};
inline const juce::Colour masterWaveRulerTick{0x48ffffff};
inline const juce::Colour masterWaveRulerText{0x8cffffff};
constexpr int masterWaveRulerWidth = 30;
constexpr float masterWaveRulerFontHeight = 9.0f;
constexpr float masterWaveOverMarkerPx = 2.0f; // the red mark at the edge over a column past 0 dBFS
// Streaming in: the render fills in from the left behind a glowing write head.
inline const juce::Colour masterWaveUnrendered{0x40ffffff}; // the dotted centre line not yet rendered
inline const juce::Colour masterWaveProgressBed{0x26ffffff};
constexpr float masterWaveDimAlpha = 0.35f;   // the previous render, until the new one sweeps over it
constexpr double masterWaveFadeInMs = 150.0;  // newly arrived columns fade in over this
constexpr int masterWaveWriteHeadGlowPx = 28; // the fade behind the write head
constexpr float masterWaveWriteHeadGlowAlpha = 0.3f;
constexpr float masterWaveWriteHeadWidth = 2.0f;
constexpr int masterWaveProgressWidth = 80; // the toolbar's progress bar
constexpr float masterWaveProgressHeight = 3.0f;
// --- The EQ editor and the Master tab's device controls ------------------------------------------
// UI/Master/EqEditor: a Pro-Q-style EQ with a live spectrum behind it. UI/Master/MasteringControls
// and MasterKnob: the compact device sections in the Mastering Assistant column.
inline const juce::Colour eqEditorBackground{0xff0e1013};
inline const juce::Colour eqEditorGrid{0x10ffffff};
inline const juce::Colour eqEditorGridStrong{0x22ffffff}; // 100 Hz, 1 kHz, 10 kHz and 0 dB
inline const juce::Colour eqEditorLabel{0xff5d636c};
inline const juce::Colour eqEditorCurve{0xffffa53d}; // the summed response
inline const juce::Colour eqEditorCurveOff{0x66ffa53d};
inline const juce::Colour eqEditorReadout{0xe0181b20}; // the hover readout's box
inline const juce::Colour eqEditorReadoutText{0xffeef1f5};
inline const juce::Colour eqSpectrumPre{0x168fb8d6}; // the mix into the chain, dim
inline const juce::Colour eqSpectrumPreLine{0x3a8fb8d6};
inline const juce::Colour eqSpectrumPost{0x2a5ec8f2}; // the chain's output, bright
inline const juce::Colour eqSpectrumPostLine{0xa05ec8f2};
inline const juce::Colour eqNodeText{0xff111214};
inline const juce::Colour eqNodeOutline{0xffeef1f5};
/** Band colours, band 1 to 8. */
inline juce::Colour eqBandColour(int band)
{
    static const juce::Colour colours[] = {juce::Colour(0xffff6b6b), juce::Colour(0xffffa53d), juce::Colour(0xfff2d35e),
                                           juce::Colour(0xff6fdc8c), juce::Colour(0xff5ec8f2), juce::Colour(0xff7f8cff),
                                           juce::Colour(0xffc38bff), juce::Colour(0xffff7ac6)};
    return colours[static_cast<size_t>(juce::jlimit(0, 7, band))];
}
constexpr float eqBandFillAlpha = 0.16f;
constexpr float eqBandLineAlpha = 0.5f;
constexpr float eqNodeRadius = 7.0f;
constexpr float eqNodeHitRadius = 11.0f;
constexpr float eqCurveThickness = 2.0f;
constexpr float eqEditorLabelFontHeight = 9.5f;
constexpr float eqNodeFontHeight = 9.5f;
constexpr float eqEditorRangeDb = 18.0f;
constexpr int eqEditorHeight = 180;
constexpr int spectrumRefreshHz = 30;

inline const juce::Colour masterControlsBackground{0xff1b1e22}; // a device section's body
inline const juce::Colour masterControlsHeader{0xff262a30};
inline const juce::Colour masterControlsOutline{0xff30353c};
inline const juce::Colour masterControlsMissing{0xff16181b}; // a device not in the chain
inline const juce::Colour masterKnobTrack{0xff0f1114};
inline const juce::Colour masterKnobBody{0xff2c3138};
inline const juce::Colour masterKnobBodyEdge{0xff3a4048};
inline const juce::Colour masterKnobArc{0xffffa53d};
inline const juce::Colour masterKnobPointer{0xffeef1f5};
inline const juce::Colour masterKnobValue{0xffd9dde3};
inline const juce::Colour masterKnobLabel{0xff8b929c};
inline const juce::Colour multibandLow{0xffff8a5c};
inline const juce::Colour multibandMid{0xfff2d35e};
inline const juce::Colour multibandHigh{0xff5ec8f2};
constexpr float masterControlsDisabledAlpha = 0.38f;
constexpr float masterKnobLabelFontHeight = 9.5f;
constexpr float masterKnobValueFontHeight = 10.0f;
constexpr float masterControlsTitleFontHeight = 11.5f;
constexpr float masterLimiterGrFontHeight = 20.0f;
constexpr int masterKnobSize = 38;
constexpr int masterKnobLabelHeight = 12;
constexpr int masterKnobColumnWidth = 56;
constexpr int masterControlsHeaderHeight = 24;
constexpr int masterControlsPadding = 8;
constexpr int masterControlsGap = 6;
constexpr int masterControlsToggleHeight = 18;
constexpr int masterControlsGrMeterWidth = 56;
constexpr int masterControlsAddButtonWidth = 54;
constexpr int masterControlsMinHeight = 180; // the controls' share of the assistant column, at least

// --- Loudness and the Master section ------------------------------------------------------------
// UI/Master: LUFS readouts, the loudness history, the gain-reduction meter, the A/B switch and the
// mastering assistant's workspace.
inline const juce::Colour masterBackground{0xff17191d};
inline const juce::Colour loudnessBed{0xff0e0f12};      // behind readouts and meters
inline const juce::Colour loudnessValue{0xffeef1f5};    // the big numbers
inline const juce::Colour loudnessUnit{0xff8b929c};     // "LUFS", "dBTP"
inline const juce::Colour loudnessOnTarget{0xff6fdc8c}; // within a dB of the target
inline const juce::Colour loudnessNearTarget{0xfff2d35e};
inline const juce::Colour loudnessOffTarget{0xffff5a5a}; // over the true-peak ceiling, or far off
inline const juce::Colour loudnessTarget{0xffffa53d};    // target markers
inline const juce::Colour loudnessHistoryLine{0xff5ec8f2};
inline const juce::Colour loudnessHistoryFill{0x265ec8f2};
inline const juce::Colour loudnessHistoryOriginal{0x80c9ced6}; // the original mix's line
inline const juce::Colour gainReduction{0xffff7a3d};
inline const juce::Colour abOriginal{0xff5ec8f2}; // the A/B switch on "Original"
inline const juce::Colour abMastered{0xffffa53d}; // ... and on "Mastered"
inline const juce::Colour assistantSummaryBullet{0xffffa53d};
constexpr float loudnessBigFontHeight = 34.0f;
constexpr float loudnessMediumFontHeight = 20.0f;
constexpr float loudnessSmallFontHeight = 12.5f;
constexpr float loudnessLabelFontHeight = 10.0f;
constexpr int loudnessHistorySeconds = 120;
constexpr int loudnessHistoryRateHz = 10; // short-term readings stored per second
constexpr int loudnessRefreshHz = 20;
constexpr float loudnessScaleTopLufs = 0.0f;
constexpr float loudnessScaleBottomLufs = -36.0f;
constexpr int masterPadding = 16;
constexpr int masterReadoutHeight = 92;
constexpr int masterHistoryHeight = 120;
constexpr int masterAbHeight = 52;
constexpr int masterAbWidth = 300;
constexpr int masterStyleButtonHeight = 30;
constexpr int masterSideWidth = 360; // the assistant column
constexpr int masterGainReductionWidth = 28;
constexpr int controlBarLoudnessWidth = 150; // the compact readout in the control bar

inline juce::Font font(float height = 13.0f, bool bold = false)
{
    return juce::Font(juce::FontOptions(height, bold ? juce::Font::bold : juce::Font::plain));
}

inline juce::Font monoFont(float height = 12.0f)
{
    return juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), height, juce::Font::plain));
}

} // namespace gedit::ui::theme
