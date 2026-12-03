// Looking Glass Bridge opens an X11 window with no class and no title and asks to be
// maximized, which leaves it short of the panel's full height. The lenticular lens
// needs every pixel, so make that window true fullscreen on the Looking Glass output.
const LKG_OUTPUT = "@LKG_OUTPUT@";   // set by install.sh (e.g. "DP-2")

function isBridgeWindow(w) {
    return w && !w.resourceClass && !w.resourceName && !w.caption && w.normalWindow;
}

function fix(w) {
    if (!isBridgeWindow(w)) return;
    if (!w.output || w.output.name !== LKG_OUTPUT) return;
    if (!w.fullScreen) {
        w.noBorder = true;
        w.fullScreen = true;
    }
}

function watch(w) {
    if (!isBridgeWindow(w)) return;
    fix(w);
    w.outputChanged.connect(function () { fix(w); });
    w.frameGeometryChanged.connect(function () { fix(w); });
}

workspace.windowAdded.connect(watch);
workspace.windowList().forEach(watch);
