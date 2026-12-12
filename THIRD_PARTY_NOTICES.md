# Third-party notices and license checklist

Hertzlocker is licensed under GPLv3; see `LICENSE`. This file records dependencies used or optionally detected by the current build. It is not a substitute for checking the exact license texts and versions in a release build.

## Qt

- Required modules: Qt Core, Widgets, and Multimedia, pinned to Qt 6.11.2 in `CMakeLists.txt`.
- Qt is available under GPL and LGPL terms as applicable to the exact module, build, and distribution. Review each module and bundled/transitive component's license, provide the required notices and license texts, and satisfy the corresponding source/relinking obligations before distributing binaries.
- Project: <https://www.qt.io/>
- License information: <https://www.qt.io/licensing/>

## LAME (optional at build time)

- The in-process MP3 encoder is linked against the system LAME library when both its development header and library are found by CMake. The current build remains usable without LAME, but MP3 export is then unavailable.
- LAME is distributed under LGPL terms; verify the exact installed version/license and include its notices, license text, and applicable source access with binary distributions.
- Project: <https://lame.sourceforge.io/>
- Source: <https://sourceforge.net/projects/lame/files/lame/>

## Release checklist

- Record the exact Qt and LAME versions used for each package and check all enabled Qt modules and transitive/bundled components individually.
- Ship the applicable copyright notices and full license texts.
- Provide corresponding source or source access and satisfy relinking/replacement requirements that apply to LGPL components.
- Ensure any packaged Qt/LAME runtime libraries and plugins are covered by the same checks; do not assume that a free-of-charge release is exempt.