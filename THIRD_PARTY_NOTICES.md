# Third-party notices and license checklist

Hertzlocker is licensed under GPLv3; see `LICENSE`. This file records dependencies used by the current build. It is not a substitute for checking the exact license texts and versions in a release build.

## Qt

- Required modules: Qt Core, Widgets, and Multimedia, pinned to Qt 6.11.2 in `CMakeLists.txt`.
- Qt is available under GPL and LGPL terms as applicable to the exact module, build, and distribution. Review each module and bundled/transitive component's license, provide the required notices and license texts, and satisfy the corresponding source/relinking obligations before distributing binaries.
- Project: <https://www.qt.io/>
- License information: <https://www.qt.io/licensing/>

## Release checklist

- Record the exact Qt version used for each package and check all enabled Qt modules and transitive/bundled components individually.
- Ship the applicable copyright notices and full license texts.
- Provide corresponding source or source access and satisfy relinking/replacement requirements that apply to LGPL components.
- Ensure any packaged Qt runtime libraries and plugins are covered by the same checks; do not assume that a free-of-charge release is exempt.