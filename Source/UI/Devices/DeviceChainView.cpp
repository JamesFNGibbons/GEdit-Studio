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

#include "UI/Devices/DeviceChainView.h"

#include "Engine/AudioEngine.h"
#include "Engine/Mastering/MasteringDevices.h"
#include "UI/Devices/DeviceBrowser.h"
#include "UI/Theme.h"

#include <algorithm>

namespace gedit::ui
{

namespace
{
constexpr const char* slotPrefix = "gedit-slot:";
constexpr int masteringChainMenuId = 10000;
constexpr int scrollBarSize = 8;
} // namespace

DeviceChainView::DeviceChainView(model::Edit& e, engine::AudioEngine& ae, const dsp::EffectRegistry& r)
    : edit(e),
      engine(ae),
      registry(r),
      abButton("A/B", theme::abOriginal),
      loudness(ae, LoudnessReadout::Layout::stacked)
{
    addButton.setTooltip("Add a device to the end of this chain (or drag one in from the browser).");
    addButton.setWantsKeyboardFocus(false);
    addButton.onClick = [this] { showAddMenu(); };
    addAndMakeVisible(addButton);

    abButton.setTooltip("A/B: lit plays the Original mix without the master devices, level-matched to the "
                        "mastered one so louder doesn't sound better. Click again for Mastered.");
    abButton.setWantsKeyboardFocus(false);
    abButton.onClick = [this] { edit.setMasterChainBypassed(!edit.getMaster().chainBypassed); };
    addChildComponent(abButton);

    viewport.setViewedComponent(&holder, false);
    viewport.setScrollBarsShown(false, true);
    viewport.setScrollBarThickness(scrollBarSize);
    addAndMakeVisible(viewport);
    addChildComponent(loudness);
    addChildComponent(gainReduction);

    edit.addListener(this);
}

DeviceChainView::~DeviceChainView() { edit.removeListener(this); }

void DeviceChainView::setTarget(std::optional<model::ChainTarget> t)
{
    if (t == target)
        return;
    target = t;
    cards.clear(); // a different chain: build its cards afresh
    updateCards();
}

void DeviceChainView::editChanged() { updateCards(); }

void DeviceChainView::updateHeader()
{
    const auto isMaster = target && target->isMaster();
    title = {};
    if (isMaster)
        title = "Master";
    else if (target)
        if (const auto* track = edit.findTrack(target->trackId))
            title = track->name;

    abButton.setVisible(isMaster);
    abButton.setToggleState(isMaster && edit.getMaster().chainBypassed, juce::dontSendNotification);
    addButton.setVisible(target.has_value() && edit.getChain(*target) != nullptr);
    loudness.setVisible(isMaster);
    gainReduction.setVisible(isMaster);
    if (isMaster)
        startTimerHz(theme::loudnessRefreshHz);
    else
        stopTimer();
}

void DeviceChainView::updateCards()
{
    const auto* chain = target ? edit.getChain(*target) : nullptr;
    if (chain == nullptr)
    {
        if (target && !target->isMaster())
            target.reset(); // the track was deleted
        cards.clear();
    }
    else
    {
        // Keep the cards of slots that still exist (in the chain's order), make the new ones.
        std::vector<std::unique_ptr<DeviceCard>> next;
        for (const auto& slot : chain->slots)
        {
            auto it = std::find_if(cards.begin(), cards.end(),
                                   [&](const auto& card) { return card != nullptr && card->getSlotId() == slot.id; });
            std::unique_ptr<DeviceCard> card;
            if (it != cards.end())
            {
                card = std::move(*it);
                card->setSlot(slot);
            }
            else
            {
                card = std::make_unique<DeviceCard>(edit, *target, slot, registry);
                holder.addAndMakeVisible(*card);
            }
            next.push_back(std::move(card));
        }
        cards = std::move(next);
    }

    updateHeader();
    resized();
    repaint();
}

void DeviceChainView::addDevice(const juce::String& typeId)
{
    if (target)
        edit.addDevice(*target, typeId);
}

void DeviceChainView::showAddMenu()
{
    if (!target)
        return;
    juce::PopupMenu menu;
    const auto descriptors = registry.getDescriptors();
    juce::String category;
    int index = 1;
    for (const auto& descriptor : descriptors)
    {
        if (descriptor.category == "Test")
        {
            ++index;
            continue;
        }
        if (descriptor.category != category)
        {
            category = descriptor.category;
            menu.addSectionHeader(category);
        }
        menu.addItem(index++, descriptor.name);
    }
    if (target->isMaster())
    {
        menu.addSeparator();
        menu.addItem(masteringChainMenuId, "Mastering Chain (EQ, Compressor, Multiband, Width, Saturation, Limiter)",
                     edit.getMaster().devices.isEmpty());
    }

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(addButton),
                       [safe = juce::Component::SafePointer<DeviceChainView>(this), descriptors](int chosen)
                       {
                           if (safe == nullptr || !safe->target)
                               return;
                           if (chosen == masteringChainMenuId)
                               safe->edit.setChain(model::ChainTarget::master(),
                                                   engine::mastering::defaultMasterChain(safe->registry),
                                                   "Add Mastering Chain");
                           else if (juce::isPositiveAndNotGreaterThan(chosen, static_cast<int>(descriptors.size())))
                               safe->addDevice(descriptors[static_cast<size_t>(chosen - 1)].id);
                       });
}

void DeviceChainView::timerCallback() { gainReduction.setReduction(engine.getMasterMeters().gainReductionDb); }

void DeviceChainView::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop(theme::deviceViewHeaderHeight);
    addButton.setBounds(header.removeFromRight(theme::deviceViewHeaderHeight + 6).reduced(2));
    if (abButton.isVisible())
        abButton.setBounds(header.removeFromRight(44).reduced(2));

    if (loudness.isVisible())
    {
        auto meter = area.removeFromRight(theme::deviceMeterWidth).reduced(theme::deviceCardGap);
        gainReduction.setBounds(meter.removeFromRight(theme::masterGainReductionWidth));
        meter.removeFromRight(4);
        loudness.setBounds(meter);
    }

    viewport.setBounds(area);
    const auto cardHeight = juce::jmax(0, area.getHeight() - scrollBarSize - 2 * theme::deviceCardGap);
    int x = theme::deviceCardGap;
    for (auto& card : cards)
    {
        card->setBounds(x, theme::deviceCardGap, card->getPreferredWidth(), cardHeight);
        x += card->getPreferredWidth() + theme::deviceCardGap;
    }
    dropSlot = {x, theme::deviceCardGap, theme::deviceDropSlotWidth, cardHeight};
    holder.setSize(juce::jmax(area.getWidth(), dropSlot.getRight() + theme::deviceCardGap),
                   area.getHeight() - scrollBarSize);
}

void DeviceChainView::paint(juce::Graphics& g)
{
    g.fillAll(theme::deviceViewBackground);

    auto header = getLocalBounds().removeFromTop(theme::deviceViewHeaderHeight);
    g.setColour(theme::panelRaised);
    g.fillRect(header);
    g.setColour(theme::text);
    g.setFont(theme::font(theme::deviceTitleFontHeight, true));
    g.drawText(target ? title + "  " + juce::String::fromUTF8("\xc2\xb7") + "  Devices" : juce::String("Devices"),
               header.withTrimmedLeft(8), juce::Justification::centredLeft, true);

    const auto content = viewport.getBounds();
    if (!target)
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::settingsTextHeight));
        g.drawText("Click a track (or the master strip in the mixer) to see its devices.", content,
                   juce::Justification::centred, true);
        return;
    }

    // The drop slot at the end of the chain, behind the (transparent) viewport.
    const auto slot = getLocalArea(&holder, dropSlot).getIntersection(content);
    if (!slot.isEmpty())
    {
        g.setColour(theme::deviceDropSlot);
        g.fillRoundedRectangle(slot.toFloat(), theme::cornerRadius * 2.0f);
        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::deviceLabelFontHeight));
        g.drawFittedText(cards.empty() ? "Drop audio effects here" : "Drop a device here", slot.reduced(6),
                         juce::Justification::centred, 3);
    }
}

void DeviceChainView::paintOverChildren(juce::Graphics& g)
{
    if (dropIndex < 0)
        return;
    // A bar in the gap where the device would land.
    const auto gapX = dropIndex < static_cast<int>(cards.size())
                          ? cards[static_cast<size_t>(dropIndex)]->getX() - theme::deviceCardGap / 2
                          : dropSlot.getX() - theme::deviceCardGap / 2;
    const auto x = getLocalPoint(&holder, juce::Point<int>(gapX, 0)).x;
    const auto content = viewport.getBounds().toFloat();
    g.setColour(theme::deviceDropMarker);
    g.fillRect(static_cast<float>(x) - theme::deviceDropMarkerWidth * 0.5f, content.getY() + 4.0f,
               theme::deviceDropMarkerWidth, content.getHeight() - 8.0f);
}

int DeviceChainView::insertIndexAt(juce::Point<int> positionInThis) const
{
    const auto x = holder.getLocalPoint(this, positionInThis).x;
    int index = 0;
    for (const auto& card : cards)
        if (card->getBounds().getCentreX() < x)
            ++index;
    return index;
}

std::optional<juce::Uuid> DeviceChainView::slotFromDrag(const juce::var& description) const
{
    const auto text = description.toString();
    if (!text.startsWith(slotPrefix))
        return std::nullopt;
    return juce::Uuid(text.fromFirstOccurrenceOf(slotPrefix, false, false));
}

bool DeviceChainView::isInterestedInDragSource(const SourceDetails& details)
{
    if (!target || edit.getChain(*target) == nullptr)
        return false;
    if (DeviceBrowser::typeIdFromDrag(details.description))
        return true;
    // A card of this chain being reordered.
    const auto slot = slotFromDrag(details.description);
    return slot && edit.getChain(*target)->find(*slot) != nullptr;
}

void DeviceChainView::itemDragEnter(const SourceDetails& details) { itemDragMove(details); }

void DeviceChainView::itemDragMove(const SourceDetails& details)
{
    if (const auto index = insertIndexAt(details.localPosition); index != dropIndex)
    {
        dropIndex = index;
        repaint();
    }
}

void DeviceChainView::itemDragExit(const SourceDetails&)
{
    dropIndex = -1;
    repaint();
}

void DeviceChainView::itemDropped(const SourceDetails& details)
{
    const auto index = insertIndexAt(details.localPosition);
    dropIndex = -1;
    repaint();
    if (!target)
        return;

    if (const auto typeId = DeviceBrowser::typeIdFromDrag(details.description))
    {
        edit.addDevice(*target, *typeId, {}, index);
        return;
    }
    if (const auto slot = slotFromDrag(details.description))
    {
        const auto* chain = edit.getChain(*target);
        const auto from = chain != nullptr ? chain->indexOf(*slot) : std::nullopt;
        if (!from)
            return;
        // Dropping after itself: removing it first shifts the later positions down by one.
        edit.moveDevice(*target, *slot, index > *from ? index - 1 : index);
    }
}

} // namespace gedit::ui
