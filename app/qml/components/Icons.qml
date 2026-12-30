pragma Singleton
pragma ComponentBehavior: Bound
import QtQuick

// Monochrome vector icon paths on a 24x24 viewBox (spec §4).
// Consumed by VIcon via QtQuick.Shapes PathSvg with CurveRenderer.
QtObject {
    readonly property var paths: ({
        // Workspace / Modes
        "show": "M 3 3 H 10 V 10 H 3 Z M 14 3 H 21 V 10 H 14 Z M 3 14 H 10 V 21 H 3 Z M 14 14 H 21 V 21 H 14 Z",
        "edit": "M 12 20 H 21 M 16.5 3.5 A 2.12 2.12 0 0 1 19.5 6.5 L 7 19 L 3 20 L 4 16 Z",
        "reflow": "M 4 6 H 20 M 4 12 H 15 M 4 18 H 18",
        "sidebar-left": "M 5 3 H 19 A 2 2 0 0 1 21 5 V 19 A 2 2 0 0 1 19 21 H 5 A 2 2 0 0 1 3 19 V 5 A 2 2 0 0 1 5 3 Z M 9 3 V 21",
        "sidebar-right": "M 5 3 H 19 A 2 2 0 0 1 21 5 V 19 A 2 2 0 0 1 19 21 H 5 A 2 2 0 0 1 3 19 V 5 A 2 2 0 0 1 5 3 Z M 15 3 V 21",
        "media-bin": "M 4 4 H 20 A 2 2 0 0 1 22 6 V 18 A 2 2 0 0 1 20 20 H 4 A 2 2 0 0 1 2 18 V 6 A 2 2 0 0 1 4 4 Z M 7 4 V 20 M 17 4 V 20 M 2 12 H 22 M 2 8 H 7 M 2 16 H 7 M 17 8 H 22 M 17 16 H 22",

        // Live & Output
        // A monitor with a pencil over its corner.
        "edit-stage": "M 11 4 H 4 A 2 2 0 0 0 2 6 V 15 A 2 2 0 0 0 4 17 H 20 A 2 2 0 0 0 22 15 V 13 M 8 21 H 16 M 12 17 V 21 M 18.5 2.8 A 1.8 1.8 0 0 1 21.2 5.5 L 14.5 12 L 11 13 L 12 9.5 Z",
        "monitor": "M 4 3 H 20 A 2 2 0 0 1 22 5 V 15 A 2 2 0 0 1 20 17 H 4 A 2 2 0 0 1 2 15 V 5 A 2 2 0 0 1 4 3 Z M 8 21 H 16 M 12 17 V 21",
        "clear-all": "M 12 2 A 10 10 0 1 0 12 22 A 10 10 0 1 0 12 2 Z M 15 9 L 9 15 M 9 9 L 15 15",
        "layers": "M 12 2 L 2 7 L 12 12 L 22 7 Z M 2 12 L 12 17 L 22 12 M 2 17 L 12 22 L 22 17",
        "play": "M 6 4 L 20 12 L 6 20 Z",
        "pause": "M 6 4 H 10 V 20 H 6 Z M 14 4 H 18 V 20 H 14 Z",
        "skip-back": "M 19 20 L 9 12 L 19 4 Z M 5 19 V 5",
        "skip-forward": "M 5 4 L 15 12 L 5 20 Z M 19 5 V 19",
        "repeat": "M 17 2 L 21 6 L 17 10 M 3 11 V 10 A 4 4 0 0 1 7 6 H 21 M 7 22 L 3 18 L 7 14 M 21 13 V 14 A 4 4 0 0 1 17 18 H 3",
        "volume": "M 11 5 L 6 9 H 2 V 15 H 6 L 11 19 Z M 15.5 8.5 A 5 5 0 0 1 15.5 15.5 M 19 5 A 10 10 0 0 1 19 19",
        "volume-off": "M 11 5 L 6 9 H 2 V 15 H 6 L 11 19 Z M 22 9 L 16 15 M 16 9 L 22 15",
        "cloud": "M 17.5 19 H 9 A 7 7 0 1 1 15.71 10 H 17.5 A 4.5 4.5 0 1 1 17.5 19 Z",
        "eye": "M 2 12 C 2 12 5.5 5 12 5 C 18.5 5 22 12 22 12 C 22 12 18.5 19 12 19 C 5.5 19 2 12 2 12 Z M 12 9 A 3 3 0 1 0 12 15 A 3 3 0 1 0 12 9 Z",
        "eye-off": "M 9.9 4.2 A 9.1 9.1 0 0 1 12 4 C 18.5 4 22 12 22 12 A 16.5 16.5 0 0 1 18.3 16.4 M 14.1 14.1 A 3 3 0 0 1 9.9 9.9 M 6.6 6.6 A 16.3 16.3 0 0 0 2 12 C 2 12 5.5 19 12 19 A 9.6 9.6 0 0 0 15.8 18.2 M 2 2 L 22 22",
        "clock": "M 12 2 A 10 10 0 1 0 12 22 A 10 10 0 1 0 12 2 Z M 12 6 V 12 L 16 14",

        // Library & Services
        "music": "M 9 18 V 5 L 21 3 V 16 M 6 21 A 3 3 0 1 0 6 15 A 3 3 0 1 0 6 21 Z M 18 19 A 3 3 0 1 0 18 13 A 3 3 0 1 0 18 19 Z",
        "list": "M 8 6 H 21 M 8 12 H 21 M 8 18 H 21 M 3 6 H 3.01 M 3 12 H 3.01 M 3 18 H 3.01",
        "folder": "M 4 4 H 9 L 11 7 H 20 A 2 2 0 0 1 22 9 V 18 A 2 2 0 0 1 20 20 H 4 A 2 2 0 0 1 2 18 V 6 A 2 2 0 0 1 4 4 Z",
        "cloud-download": "M 12 13 V 21 M 8 17 L 12 21 L 16 17 M 20 16.6 A 4.5 4.5 0 0 0 17.5 8 H 16.3 A 7 7 0 1 0 4 14.9",
        "search": "M 11 3 A 8 8 0 1 0 11 19 A 8 8 0 1 0 11 3 Z M 21 21 L 16.65 16.65",
        "plus": "M 12 5 V 19 M 5 12 H 19",
        "minus": "M 5 12 H 19",
        "trash": "M 3 6 H 21 M 19 6 V 20 A 2 2 0 0 1 17 22 H 7 A 2 2 0 0 1 5 20 V 6 M 8 6 V 4 A 2 2 0 0 1 10 2 H 14 A 2 2 0 0 1 16 4 V 6 M 10 11 V 17 M 14 11 V 17",
        "copy": "M 10 8 H 20 A 2 2 0 0 1 22 10 V 20 A 2 2 0 0 1 20 22 H 10 A 2 2 0 0 1 8 20 V 10 A 2 2 0 0 1 10 8 Z M 4 16 A 2 2 0 0 1 2 14 V 4 A 2 2 0 0 1 4 2 H 14 A 2 2 0 0 1 16 4",
        "more-horizontal": "M 12 11 A 1 1 0 1 0 12 13 A 1 1 0 1 0 12 11 Z M 19 11 A 1 1 0 1 0 19 13 A 1 1 0 1 0 19 11 Z M 5 11 A 1 1 0 1 0 5 13 A 1 1 0 1 0 5 11 Z",

        // Editor & Template
        "palette": "M 12 2 A 10 10 0 0 0 2 12 A 10 10 0 0 0 12 22 A 2 2 0 0 0 14 20 C 14 19.5 13.8 19 13.5 18.6 C 13.2 18.2 13 17.7 13 17 A 2 2 0 0 1 15 15 H 17 A 5 5 0 0 0 22 10 C 22 5.6 17.5 2 12 2 Z M 7.5 10.5 H 7.51 M 10.5 7.5 H 10.51 M 15 7.5 H 15.01 M 17.5 10.5 H 17.51",
        "type": "M 4 7 V 4 H 20 V 7 M 9 20 H 15 M 12 4 V 20",
        "align-left": "M 3 6 H 21 M 3 12 H 15 M 3 18 H 18",
        "align-center": "M 3 6 H 21 M 6 12 H 18 M 4 18 H 20",
        "align-right": "M 3 6 H 21 M 9 12 H 21 M 6 18 H 21",
        "align-justify": "M 3 6 H 21 M 3 12 H 21 M 3 18 H 21",
        "align-top": "M 4 4 H 20 M 7 9 H 17 M 9 14 H 15",
        "align-middle": "M 4 12 H 20 M 7 7 H 17 M 7 17 H 17",
        "align-bottom": "M 4 20 H 20 M 7 15 H 17 M 9 10 H 15",
        "file-text": "M 14 2 H 6 A 2 2 0 0 0 4 4 V 20 A 2 2 0 0 0 6 22 H 18 A 2 2 0 0 0 20 20 V 8 Z M 14 2 V 8 H 20 M 8 13 H 16 M 8 17 H 16 M 8 9 H 10",
        "image": "M 5 3 H 19 A 2 2 0 0 1 21 5 V 19 A 2 2 0 0 1 19 21 H 5 A 2 2 0 0 1 3 19 V 5 A 2 2 0 0 1 5 3 Z M 9 7 A 1.5 1.5 0 1 0 9 10 A 1.5 1.5 0 1 0 9 7 Z M 21 15 L 16 10 L 5 21",
        "sparkles": "M 12 3 L 13.9 8.6 L 19.5 10.5 L 13.9 12.4 L 12 18 L 10.1 12.4 L 4.5 10.5 L 10.1 8.6 Z M 19 15 V 19 M 17 17 H 21 M 5 3 V 6 M 3.5 4.5 H 6.5",
        "sliders": "M 4 6 H 20 M 4 12 H 20 M 4 18 H 20 M 9 3 V 9 M 15 9 V 15 M 11 15 V 21",
        "ruler": "M 3 3 H 21 V 9 H 9 V 21 H 3 Z M 13 3 V 6 M 17 3 V 6 M 3 13 H 6 M 3 17 H 6",
        "settings": "M 10.48 4.86 L 10.81 2.27 L 13.19 2.27 L 13.52 4.86 L 15.98 5.88 L 18.03 4.28 L 19.72 5.97 L 18.12 8.02 L 19.14 10.48 L 21.73 10.81 L 21.73 13.19 L 19.14 13.52 L 18.12 15.98 L 19.72 18.03 L 18.03 19.72 L 15.98 18.12 L 13.52 19.14 L 13.19 21.73 L 10.81 21.73 L 10.48 19.14 L 8.02 18.12 L 5.97 19.72 L 4.28 18.03 L 5.88 15.98 L 4.86 13.52 L 2.27 13.19 L 2.27 10.81 L 4.86 10.48 L 5.88 8.02 L 4.28 5.97 L 5.97 4.28 L 8.02 5.88 Z M 15 12 A 3 3 0 1 0 9 12 A 3 3 0 1 0 15 12 Z",
        "check": "M 20 6 L 9 17 L 4 12",
        "chevron-right": "M 9 18 L 15 12 L 9 6",
        "chevron-down": "M 6 9 L 12 15 L 18 9",
        "chevron-left": "M 15 18 L 9 12 L 15 6",
        "chevron-up": "M 18 15 L 12 9 L 6 15",
        "zoom-in": "M 11 3 A 8 8 0 1 0 11 19 A 8 8 0 1 0 11 3 Z M 21 21 L 16.65 16.65 M 11 8 V 14 M 8 11 H 14",
        "zoom-out": "M 11 3 A 8 8 0 1 0 11 19 A 8 8 0 1 0 11 3 Z M 21 21 L 16.65 16.65 M 8 11 H 14",

        // Operator controls & status
        "zap": "M 13 2 L 3 14 H 12 L 11 22 L 21 10 H 12 Z",
        "x": "M 18 6 L 6 18 M 6 6 L 18 18",
        "alert-triangle": "M 10.29 3.86 L 1.82 18 A 2 2 0 0 0 3.53 21 H 20.47 A 2 2 0 0 0 22.18 18 L 13.71 3.86 A 2 2 0 0 0 10.29 3.86 Z M 12 9 V 13 M 12 17 H 12.01",
        "alert-circle": "M 12 2 A 10 10 0 1 0 12 22 A 10 10 0 1 0 12 2 Z M 12 8 V 12 M 12 16 H 12.01",
        "refresh-cw": "M 21 4 V 10 H 15 M 3 20 V 14 H 9 M 20.49 9 A 9 9 0 0 0 5.64 5.64 L 3 8 M 21 16 L 18.36 18.36 A 9 9 0 0 1 3.51 15",
        "link": "M 10 13 A 5 5 0 0 0 17.54 13.54 L 20.54 10.54 A 5 5 0 0 0 13.47 3.47 L 11.75 5.18 M 14 11 A 5 5 0 0 0 6.46 10.46 L 3.46 13.46 A 5 5 0 0 0 10.53 20.53 L 12.24 18.82",
        "unlink": "M 18.84 12.25 L 20.56 10.53 A 5 5 0 0 0 13.49 3.46 L 11.77 5.18 M 5.16 11.75 L 3.44 13.47 A 5 5 0 0 0 10.51 20.54 L 12.23 18.82 M 8 2 V 5 M 2 8 H 5 M 16 19 V 22 M 19 16 H 22",
        "flip-horizontal": "M 3 7 L 8 12 L 3 17 Z M 21 7 L 16 12 L 21 17 Z M 12 2 V 4 M 12 8 V 10 M 12 14 V 16 M 12 20 V 22",
        "flip-vertical": "M 7 3 L 12 8 L 17 3 Z M 7 21 L 12 16 L 17 21 Z M 2 12 H 4 M 8 12 H 10 M 14 12 H 16 M 20 12 H 22",
        "rotate-ccw": "M 3 12 A 9 9 0 1 0 6 5.3 L 3 8 M 3 3 V 8 H 8",
        "video": "M 23 7 L 16 12 L 23 17 Z M 3 5 H 14 A 2 2 0 0 1 16 7 V 17 A 2 2 0 0 1 14 19 H 3 A 2 2 0 0 1 1 17 V 7 A 2 2 0 0 1 3 5 Z",
        "arrow-up": "M 12 19 V 5 M 5 12 L 12 5 L 19 12",
        "arrow-down": "M 12 5 V 19 M 19 12 L 12 19 L 5 12"
    })

    readonly property list<string> names: Object.keys(paths)

    function has(name: string): bool {
        return name !== "" && Object.prototype.hasOwnProperty.call(paths, name)
    }

    function pathFor(name: string): string {
        return has(name) ? String(paths[name]) : ""
    }
}
