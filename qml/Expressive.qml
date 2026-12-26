// Tender design tokens — M3 Expressive (springs, shapes, radii, glass).
// Values follow Mobile-Design's M3 Expressive tokens:
//   shared/tokens.css (shape scale, spring durations, type scale, color roles)
//   shared/glass.css  (glass recipe: dim 35%, regular bg, border/hairline)
// `dark` is driven by ShellController (theme.mode: system / light / dark);
// every role below is bound to it so all windows switch live.
pragma Singleton
import QtQuick

QtObject {
    property bool dark: true
    // M5: accent name from Settings (20 Metro colors; default cobalt keeps the
    // original M3 palette). `accent` is bound by BrowserWindow to browser.accentName.
    // Breezer accent extension (local divergence from Tender's Expressive.qml;
    // tools/sync-tender-ui.ps1 preserves this file when the marker is present).
    property string accent: "cobalt"
    readonly property var accentTable: ({
        "amber": "#FFB900",
        "brown": "#825A2C",
        "cobalt": "#0050EF",
        "crimson": "#A20025",
        "cyan": "#1BA1E2",
        "emerald": "#008A00",
        "green": "#60A917",
        "indigo": "#6A00FF",
        "lime": "#A4C400",
        "magenta": "#D80073",
        "mauve": "#76608A",
        "olive": "#6D8764",
        "orange": "#FA6800",
        "pink": "#F472D0",
        "purple": "#7A3B7E",
        "red": "#E51400",
        "sienna": "#A0522D",
        "steel": "#647687",
        "teal": "#00ABA9",
        "violet": "#AA00FF"
    })
    readonly property bool customAccent: accent !== "" && accent !== "cobalt"
    readonly property color accentColor: accentTable[accent] !== undefined
        ? accentTable[accent] : accentTable["cobalt"]
    // Name must not start with `on` + capital: QML parses `onXxx:` as a signal
    // handler and silently skips the binding (accent color stayed black).
    // Contrast is computed against `primary` (the actual accent surface), not
    // the raw accent, so it stays legible in dark mode where primary is lighter.
    readonly property color accentForeground: contrastColor(primary)

    // ---------- M3 Expressive shape scale (dp) ----------
    readonly property int shapeNone: 0
    readonly property int shapeXs: 4
    readonly property int shapeSm: 8
    readonly property int shapeMd: 12
    readonly property int shapeLg: 16
    readonly property int shapeLgInc: 20
    readonly property int shapeXl: 28
    readonly property int shapeXlInc: 32
    readonly property int shapeXxl: 48
    readonly property int shapeFull: 9999

    // ---------- M3 color roles (theme-aware) ----------
    readonly property color surface: dark ? "#141218" : "#FEF7FF"
    readonly property color surfaceContainerLowest: dark ? "#0F0D13" : "#FFFFFF"
    readonly property color surfaceContainerLow: dark ? "#1D1B20" : "#F7F2FA"
    readonly property color surfaceContainer: dark ? "#211F26" : "#F3EDF7"
    readonly property color surfaceContainerHigh: dark ? "#2B2930" : "#ECE6F0"
    readonly property color surfaceContainerHighest: dark ? "#36343B" : "#E6E0E9"
    readonly property color content: dark ? "#E6E0E9" : "#1D1B20"
    readonly property color contentVariant: dark ? "#CAC4D0" : "#49454F"
    readonly property color outline: dark ? "#938F99" : "#79747E"
    readonly property color outlineVariant: dark ? "#49454F" : "#CAC4D0"
    readonly property color primary: customAccent
        ? tunedPrimary(accentColor, dark)
        : (dark ? "#D0BCFF" : "#6750A4")
    readonly property color contentPrimary: customAccent
        ? accentForeground
        : (dark ? "#381E72" : "#FFFFFF")
    readonly property color primaryContainer: customAccent
        ? tonalContainer(accentColor, dark)
        : (dark ? "#4F378B" : "#EADDFF")
    readonly property color contentPrimaryContainer: customAccent
        ? tonalOnContainer(accentColor, dark)
        : (dark ? "#EADDFF" : "#21005D")
    readonly property color secondaryContainer: dark ? "#4A4458" : "#E8DEF8"
    readonly property color contentSecondaryContainer: dark ? "#E8DEF8" : "#1D192B"
    readonly property color tertiaryContainer: dark ? "#633B48" : "#FFD8E4"
    readonly property color contentTertiaryContainer: dark ? "#FFD8E4" : "#31111D"
    readonly property color error: dark ? "#F2B8B5" : "#B3261E"
    readonly property color contentError: dark ? "#601410" : "#FFFFFF"

    // Compatibility aliases used by existing pages/components (kept dynamic).
    readonly property color surfaceLight: surface
    readonly property color surfaceContainerLowLight: surfaceContainerLow
    readonly property color surfaceContainerHighLight: surfaceContainerHigh
    readonly property color contentLight: content
    readonly property color contentVariantLight: contentVariant
    readonly property color outlineLight: outline
    readonly property color outlineVariantLight: outlineVariant
    readonly property color primaryLight: primary
    readonly property color contentPrimaryLight: contentPrimary
    readonly property color primaryContainerLight: primaryContainer
    readonly property color contentPrimaryContainerLight: contentPrimaryContainer

    // ---------- M3 Expressive springs / motion durations (ms) ----------
    readonly property int motionExpressiveFastSpatial: 350
    readonly property int motionExpressiveDefaultSpatial: 500
    readonly property int motionExpressiveSlowSpatial: 650
    readonly property int motionExpressiveFastEffects: 150
    readonly property int motionExpressiveDefaultEffects: 200
    readonly property int motionExpressiveSlowEffects: 300
    readonly property real springOvershoot: 1.12

    readonly property var motion: ({
        "quick": motionExpressiveFastEffects,
        "fast": motionExpressiveFastSpatial,
        "normal": motionExpressiveDefaultSpatial,
        "slow": motionExpressiveSlowSpatial,
        "flip": motionExpressiveDefaultSpatial
    })
    readonly property var curveMain: [0.2, 0.0, 0.0, 1.0]
    readonly property var curveOut: [0.0, 0.0, 0.2, 1.0]
    readonly property var curveIn: [0.4, 0.0, 1.0, 1.0]

    // ---------- M3 Expressive type scale ----------
    readonly property var type: ({
        "display": {"size": 57, "lineHeight": 64, "weight": 400, "letterSpacing": 0.0},
        "headline": {"size": 32, "lineHeight": 40, "weight": 400, "letterSpacing": 0.0},
        "title": {"size": 28, "lineHeight": 36, "weight": 400, "letterSpacing": 0.0},
        "titleMedium": {"size": 16, "lineHeight": 24, "weight": 500, "letterSpacing": 0.2},
        "subtitle": {"size": 22, "lineHeight": 28, "weight": 500, "letterSpacing": 0.0},
        "body": {"size": 16, "lineHeight": 24, "weight": 400, "letterSpacing": 0.2},
        "bodyMedium": {"size": 14, "lineHeight": 20, "weight": 400, "letterSpacing": 0.2},
        "caption": {"size": 12, "lineHeight": 16, "weight": 500, "letterSpacing": 0.4},
        "labelLarge": {"size": 14, "lineHeight": 20, "weight": 500, "letterSpacing": 0.1},
        "labelMedium": {"size": 12, "lineHeight": 16, "weight": 500, "letterSpacing": 0.4}
    })

    // ---------- Layout grid ----------
    readonly property var grid: ({
        "unit": 20,
        "gutter": 12,
        "tile": 120,
        "tileWide": 252,
        "tileLarge": 252,
        "margin": 24
    })

    // ---------- Liquid glass recipe (Mobile-Design shared/glass.css) ----------
    readonly property int glassBlur: 24
    readonly property color glassDim: dark ? "#59000000" : "#33000000"
    readonly property color glassRegularBg: dark ? "#B3211F26" : "#CCFEF7FF"
    readonly property color glassClearBg: dark ? "#4DFFFFFF" : "#66FFFFFF"
    readonly property color glassBorder: dark ? "#2EFFFFFF" : "#24000000"
    readonly property color glassHairline: dark ? "#40FFFFFF" : "#B3FFFFFF"
    readonly property color glassFallbackBg: dark ? "#211F26" : "#F4F4F8"
    readonly property color scrim: dark ? "#8C000000" : "#66000000"

    // Legacy semantic aliases.
    readonly property color ink: content
    readonly property color paper: surface
    readonly property color chrome: surfaceContainer
    readonly property color chrome2: surfaceContainerHigh
    readonly property color line: outlineVariant
    readonly property color muted: contentVariant
    readonly property color hover: dark ? "#14FFFFFF" : "#14000000"
    readonly property color press: dark ? "#22FFFFFF" : "#22000000"

    readonly property string fontFamily: "Segoe UI"

    function withAlpha(c, a) {
        if (typeof c === "string") {
            var s = c
            if (s.charAt(0) === "#") {
                if (s.length === 7)
                    return Qt.rgba(parseInt(s.substr(1, 2), 16) / 255,
                                   parseInt(s.substr(3, 2), 16) / 255,
                                   parseInt(s.substr(5, 2), 16) / 255, a)
                if (s.length === 9)
                    return Qt.rgba(parseInt(s.substr(3, 2), 16) / 255,
                                   parseInt(s.substr(5, 2), 16) / 255,
                                   parseInt(s.substr(7, 2), 16) / 255, a)
            }
            return Qt.rgba(0, 0, 0, a)
        }
        return Qt.rgba(c.r, c.g, c.b, a)
    }

    // Accepts a QML color or a #RRGGBB / #AARRGGBB string; returns [r, g, b].
    function colorParts(c) {
        if (typeof c === "string") {
            var s = c
            if (s.charAt(0) === "#") {
                if (s.length === 7)
                    return [parseInt(s.substr(1, 2), 16) / 255,
                            parseInt(s.substr(3, 2), 16) / 255,
                            parseInt(s.substr(5, 2), 16) / 255]
                if (s.length === 9)
                    return [parseInt(s.substr(3, 2), 16) / 255,
                            parseInt(s.substr(5, 2), 16) / 255,
                            parseInt(s.substr(7, 2), 16) / 255]
            }
            return [0, 0, 0]
        }
        return [c.r, c.g, c.b]
    }

    // WCAG 2.x relative luminance / contrast ratio.
    function luminance(c) {
        function linear(v) {
            return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
        }
        var p = colorParts(c)
        return 0.2126 * linear(p[0]) + 0.7152 * linear(p[1]) + 0.0722 * linear(p[2])
    }

    function contrastRatio(a, b) {
        var la = luminance(a)
        var lb = luminance(b)
        return (Math.max(la, lb) + 0.05) / (Math.min(la, lb) + 0.05)
    }

    // Readable foreground (dark ink or white) for an arbitrary background color.
    // Picks whichever of the two yields the higher real WCAG contrast.
    function contrastColor(c) {
        var ink = "#1D1B20"
        var white = "#FFFFFF"
        return contrastRatio(c, ink) >= contrastRatio(c, white) ? ink : white
    }

    // Custom accent -> `primary`: keep the accent hue, but guarantee >= 3:1
    // against the surface containers controls are drawn on. Light theme darkens
    // bright accents (amber/lime/pink/teal/...); dark theme lightens dark ones
    // while leaving already-light accents unchanged (no wash-out to white).
    function tunedPrimary(base, isDark) {
        var h = base.hslHue
        var s = base.hslSaturation
        var l = isDark ? Math.max(base.hslLightness, 0.62)
                       : Math.min(base.hslLightness, 0.45)
        var c = Qt.hsla(h, s, l, 1)
        var backdrop = isDark ? "#2B2930" : "#ECE6F0"
        for (var i = 0; i < 40 && contrastRatio(c, backdrop) < 3.0; ++i) {
            l = isDark ? Math.min(1.0, l + 0.02) : Math.max(0.0, l - 0.02)
            c = Qt.hsla(h, s, l, 1)
        }
        return c
    }

    // Custom accent -> primaryContainer / contentPrimaryContainer: quiet tonal
    // variants with fixed lightness bands (M3-ish tone mapping) so selected
    // rows, chips and text selection stay legible for all 20 accents.
    function tonalContainer(base, isDark) {
        var cs = Math.min(0.85, base.hslSaturation * 0.6 + 0.08)
        return Qt.hsla(base.hslHue, cs, isDark ? 0.28 : 0.90, 1)
    }

    function tonalOnContainer(base, isDark) {
        var os = Math.min(0.9, base.hslSaturation * 0.85 + 0.05)
        return Qt.hsla(base.hslHue, os, isDark ? 0.88 : 0.22, 1)
    }
}
