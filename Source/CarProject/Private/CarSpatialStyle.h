#pragma once

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/SlateTypes.h"

namespace CarSpatialStyle
{
// Legacy / Infotainment tokens (preserved for CarInfotainment.cpp)
inline const FLinearColor Ink(FColor(27, 33, 42));
inline const FLinearColor SecondaryInk(FColor(66, 76, 91));
inline const FLinearColor FocusInk(FColor(24, 67, 137));
inline const FLinearColor NightInk(FColor(242, 246, 252));
inline const FLinearColor NightSecondaryInk(FColor(178, 190, 206));
inline const FLinearColor NightAccent(FColor(168, 206, 255));
inline const FLinearColor NightSurface(FColor(18, 22, 30));
inline const FLinearColor NightCard(FColor(36, 43, 56));

inline const FSlateRoundedBoxBrush Window(FLinearColor(FColor(227, 231, 236, 234)), 32,
    FLinearColor(FColor(255, 255, 255, 174)), 2);
inline const FSlateRoundedBoxBrush Toolbar(FLinearColor(FColor(232, 236, 242, 240)), 30,
    FLinearColor(FColor(255, 255, 255, 192)), 2);
inline const FSlateRoundedBoxBrush Selection(FLinearColor(FColor(186, 210, 245)), 16,
    FLinearColor(FColor(58, 100, 166)), 2);
inline const FSlateRoundedBoxBrush Clear(FLinearColor::Transparent, 18);

// Apple Vision Pro — Dark Obsidian Glass Design System (熏黑曜石玻璃)
inline const FLinearColor GalleryInk(FColor(250, 252, 255, 252));         // Crisp optical white
inline const FLinearColor GalleryMuted(FColor(206, 215, 228, 240));       // Bright silver mist
inline const FLinearColor GallerySubtle(FColor(192, 204, 222, 228));      // Crisp legible subtitle over bright sky/MR
inline const FLinearColor GalleryAccent(FColor(248, 220, 174, 255));      // Luxury champagne-platinum
inline const FLinearColor ObsidianInk(FColor(12, 16, 24, 255));           // Dark ink on frosted-white active pills
inline const FLinearColor DividerTint(FColor(255, 255, 255, 42));         // Whisper-thin glass divider

// Main Window Glass — rich smoked obsidian with crisp 1.35px specular rim
inline const FSlateRoundedBoxBrush GalleryWindow(
    FLinearColor(FColor(11, 14, 21, 204)), 34.0f,
    FLinearColor(FColor(255, 255, 255, 92)), 1.35f);

// Floating Dock / Ornament Glass Capsule — full pill with brighter optical rim
inline const FSlateRoundedBoxBrush GalleryToolbar(
    FLinearColor(FColor(13, 17, 25, 210)), 42.0f,
    FLinearColor(FColor(255, 255, 255, 112)), 1.4f);

// Compact Status / Floating Caption Pill
inline const FSlateRoundedBoxBrush GalleryCaption(
    FLinearColor(FColor(11, 14, 21, 198)), 20.0f,
    FLinearColor(FColor(255, 255, 255, 76)), 1.0f);

// Concentric Inner Glass Tiles (radius 18 = 34 outer - 16 inset)
inline const FSlateRoundedBoxBrush GalleryTile(
    FLinearColor(FColor(255, 255, 255, 16)), 18.0f,
    FLinearColor(FColor(255, 255, 255, 28)), 1.0f);

inline const FSlateRoundedBoxBrush GalleryTileHover(
    FLinearColor(FColor(255, 255, 255, 42)), 18.0f,
    FLinearColor(FColor(255, 255, 255, 136)), 1.35f);

inline const FSlateRoundedBoxBrush GalleryTilePressed(
    FLinearColor(FColor(245, 216, 168, 54)), 18.0f,
    FLinearColor(FColor(248, 224, 182, 210)), 1.5f);

// Active / Selected State — luminous translucent champagne-platinum glass (not muddy brown)
inline const FSlateRoundedBoxBrush GallerySelected(
    FLinearColor(FColor(235, 206, 158, 44)), 18.0f,
    FLinearColor(FColor(248, 222, 178, 208)), 1.6f);

inline const FSlateRoundedBoxBrush GallerySelectedHover(
    FLinearColor(FColor(242, 214, 168, 64)), 18.0f,
    FLinearColor(FColor(255, 232, 194, 238)), 1.8f);

// VisionOS Control Center circular icon wells
inline const FSlateRoundedBoxBrush GalleryIconBadge(
    FLinearColor(FColor(255, 255, 255, 22)), 27.0f,
    FLinearColor(FColor(255, 255, 255, 46)), 1.0f);

inline const FSlateRoundedBoxBrush GalleryActiveBadge(
    FLinearColor(FColor(245, 216, 168, 228)), 27.0f,
    FLinearColor(FColor(255, 238, 206, 245)), 1.25f);

// VisionOS Signature Frosted Pearl-White Active Pill (for primary CTA & active Dock items)
inline const FSlateRoundedBoxBrush PrimaryPillNormal(
    FLinearColor(FColor(244, 247, 252, 232)), 24.0f,
    FLinearColor(FColor(255, 255, 255, 248)), 1.25f);

inline const FSlateRoundedBoxBrush PrimaryPillHover(
    FLinearColor(FColor(255, 255, 255, 248)), 24.0f,
    FLinearColor(FColor(255, 255, 255, 255)), 1.5f);

inline const FSlateRoundedBoxBrush PrimaryPillPressed(
    FLinearColor(FColor(220, 226, 236, 236)), 24.0f,
    FLinearColor(FColor(255, 255, 255, 240)), 1.5f);

// Dock Active Pill (32px concentric pill inside 42px Dock capsule)
inline const FSlateRoundedBoxBrush DockActiveNormal(
    FLinearColor(FColor(244, 247, 252, 230)), 32.0f,
    FLinearColor(FColor(255, 255, 255, 246)), 1.25f);

inline const FSlateRoundedBoxBrush DockActiveHover(
    FLinearColor(FColor(255, 255, 255, 248)), 32.0f,
    FLinearColor(FColor(255, 255, 255, 255)), 1.5f);

inline const FSlateRoundedBoxBrush DockHoverGlass(
    FLinearColor(FColor(255, 255, 255, 36)), 32.0f,
    FLinearColor(FColor(255, 255, 255, 92)), 1.0f);

inline const FSlateRoundedBoxBrush DockPressedGlass(
    FLinearColor(FColor(255, 255, 255, 58)), 32.0f,
    FLinearColor(FColor(255, 255, 255, 148)), 1.25f);

// Circular Obsidian Glass Orb (Launcher & Header Close Buttons)
inline const FSlateRoundedBoxBrush LauncherSurface(
    FLinearColor(FColor(18, 22, 31, 202)), 42.0f,
    FLinearColor(FColor(255, 255, 255, 128)), 1.5f);

inline const FSlateRoundedBoxBrush CircleGlassButton(
    FLinearColor(FColor(255, 255, 255, 20)), 22.0f,
    FLinearColor(FColor(255, 255, 255, 58)), 1.15f);

inline const FSlateRoundedBoxBrush CircleGlassHover(
    FLinearColor(FColor(255, 255, 255, 58)), 22.0f,
    FLinearColor(FColor(255, 255, 255, 178)), 1.35f);

inline const FSlateRoundedBoxBrush CircleGlassPressed(
    FLinearColor(FColor(245, 216, 168, 86)), 22.0f,
    FLinearColor(FColor(255, 232, 194, 220)), 1.5f);

// Media Card Bottom Gradient Scrim Pill & Specular Ring
inline const FSlateRoundedBoxBrush PhotoScrim(
    FLinearColor(FColor(10, 12, 18, 178)), 12.0f,
    FLinearColor(FColor(255, 255, 255, 24)), 0.75f);

inline const FSlateRoundedBoxBrush Hairline(
    FLinearColor(FColor(255, 255, 255, 32)), 1.0f);

inline const FSlateRoundedBoxBrush GuideEcho(
    FLinearColor(FColor(235, 206, 158, 48)), 20.0f,
    FLinearColor(FColor(245, 216, 168, 128)), 1.2f);

inline const FSlateRoundedBoxBrush GuideWave(FLinearColor::White, 4.0f);

inline const FButtonStyle& GalleryButton(bool bSelected = false)
{
    static const FButtonStyle Standard = FButtonStyle()
        .SetNormal(GalleryTile)
        .SetHovered(GalleryTileHover)
        .SetPressed(GalleryTilePressed)
        .SetNormalPadding(FMargin(0))
        .SetPressedPadding(FMargin(0));
    static const FButtonStyle Selected = FButtonStyle()
        .SetNormal(GallerySelected)
        .SetHovered(GallerySelectedHover)
        .SetPressed(GalleryTilePressed)
        .SetNormalPadding(FMargin(0))
        .SetPressedPadding(FMargin(0));
    return bSelected ? Selected : Standard;
}

inline const FButtonStyle& PrimaryPillButton()
{
    static const FButtonStyle Style = FButtonStyle()
        .SetNormal(PrimaryPillNormal)
        .SetHovered(PrimaryPillHover)
        .SetPressed(PrimaryPillPressed)
        .SetNormalPadding(FMargin(0))
        .SetPressedPadding(FMargin(0));
    return Style;
}

inline const FButtonStyle& CloseOrbButton()
{
    static const FButtonStyle Style = FButtonStyle()
        .SetNormal(CircleGlassButton)
        .SetHovered(CircleGlassHover)
        .SetPressed(CircleGlassPressed)
        .SetNormalPadding(FMargin(0))
        .SetPressedPadding(FMargin(0));
    return Style;
}

inline const FButtonStyle& DockButton(bool bSelected)
{
    static const FButtonStyle Standard = FButtonStyle()
        .SetNormal(Clear)
        .SetHovered(DockHoverGlass)
        .SetPressed(DockPressedGlass)
        .SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
    static const FButtonStyle Selected = FButtonStyle()
        .SetNormal(DockActiveNormal)
        .SetHovered(DockActiveHover)
        .SetPressed(PrimaryPillPressed)
        .SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
    return bSelected ? Selected : Standard;
}

inline const FButtonStyle& LauncherButton()
{
    static const FButtonStyle Style = FButtonStyle()
        .SetNormal(LauncherSurface)
        .SetHovered(FSlateRoundedBoxBrush(FLinearColor(FColor(44, 52, 68, 222)), 42.0f,
            FLinearColor(FColor(255, 255, 255, 218)), 1.8f))
        .SetPressed(FSlateRoundedBoxBrush(FLinearColor(FColor(244, 247, 252, 232)), 42.0f,
            FLinearColor(FColor(255, 255, 255, 255)), 2.0f))
        .SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
    return Style;
}

inline const FButtonStyle& Button(bool bSelected = false)
{
    static const FButtonStyle Standard = FButtonStyle()
        .SetNormal(FSlateRoundedBoxBrush(FLinearColor(FColor(197, 205, 216, 213)), 20))
        .SetHovered(FSlateRoundedBoxBrush(FLinearColor(FColor(251, 253, 255)), 20,
            FLinearColor(FColor(63, 109, 183)), 2))
        .SetPressed(FSlateRoundedBoxBrush(FLinearColor(FColor(161, 192, 237)), 20,
            FLinearColor(FColor(45, 88, 155)), 2))
        .SetNormalPadding(FMargin(0))
        .SetPressedPadding(FMargin(0, 2, 0, 0));
    static const FButtonStyle Selected = FButtonStyle(Standard).SetNormal(Selection);
    return bSelected ? Selected : Standard;
}

inline const FButtonStyle& MenuButton()
{
    static const FButtonStyle Style = FButtonStyle(Button()).SetNormal(Toolbar);
    return Style;
}

inline const FButtonStyle& NightButton()
{
    static const FButtonStyle Style = FButtonStyle()
        .SetNormal(FSlateRoundedBoxBrush(FLinearColor(FColor(47, 55, 68)), 20))
        .SetHovered(FSlateRoundedBoxBrush(FLinearColor(FColor(62, 76, 97)), 20, NightAccent, 2))
        .SetPressed(FSlateRoundedBoxBrush(FLinearColor(FColor(73, 97, 134)), 20, NightAccent, 2))
        .SetNormalPadding(FMargin(0))
        .SetPressedPadding(FMargin(0, 2, 0, 0));
    return Style;
}
}
