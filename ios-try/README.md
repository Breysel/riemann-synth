# Being tried: the plugin on iPad and iPhone (AUv3)

Branch `ios-auv3-try` only. The question: does the plugin's web window work inside an iOS Audio Unit (AUv3), the
extension inside an app that iPad and iPhone music apps load? Nothing here reaches `main` or a release.

- `CMakeLists.txt`, iOS only: the formats are JUCE's Standalone (the app) with the AUv3 inside it, iOS 16 and up.
- `plugin/src/Editor.cpp`, iOS only: the window takes whatever size the host gives and the page fills it (scrolling
  when the host is shorter than the face), and three moments go to the system log (`RIEMANN-AUV3 editor`, `hello`,
  `drawn`). The desktop window is unchanged.
- `ios-try/host`: a small host app (XcodeGen spec) that loads the plugin as an iOS host does, renders a note offline,
  asks for the plugin's view and shows it in a magenta slot; its UI test taps Play.
- `ios-try/run.sh`, `ios-try/timing.py`: what `.github/workflows/ios-try.yml` runs in an iPad and an iPhone simulator.

Simulator only: ad hoc signatures, no Apple account, no secrets.
