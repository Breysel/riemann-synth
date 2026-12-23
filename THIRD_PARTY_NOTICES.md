# Third-party notices

The Riemann Synth plugin (VST 3 and Audio Unit for macOS, VST 3 for Windows) contains the code and data listed
below. The full licence texts are in [`licenses/`](licenses/).

**How the plugin binary is licensed.** It is a combined work. The Riemann synth's own code is GPL-3.0-or-later
(`LICENSE`). JUCE is used under the GNU Affero General Public License version 3 (`licenses/AGPL-3.0.txt`). GPLv3
section 13 and AGPLv3 section 13 allow the two to be combined and conveyed together; each part stays under its own
licence, and the AGPL's section 13 (users interacting over a network) applies to the combination. The permissive
components below are compatible with both and keep their own notices.

**Source.** The source of a release is this repository at the commit named in the release, with JUCE at the commit
pinned in `libs/JUCE` (8.0.15, 91ad83ae). GitHub's automatic "Source code" archives leave the JUCE submodule out:
`git clone --recurse-submodules` gets both. Microsoft's WebView2 loader (Windows only) is published by Microsoft in
binary form only; see its entry.

**Changed.** From version 0.1.1 on (December 2026) the VST 3 is built with one JUCE file changed by the Riemann synth's
project: `juce_audio_plugin_client_VST3.cpp` gives a host seven MIDI parameters instead of 2,080.
`CMakeLists.txt` makes the changed copy in the build folder and holds the change in full; `libs/JUCE` stays as published.

## In the plugin binaries

| Component | Version | Licence (SPDX) | Copyright | In | Full text |
| --- | --- | --- | --- | --- | --- |
| Riemann synth (dsp/, plugin/, zeta/partials.h, web/ face) | 0.1.1 | GPL-3.0-or-later | Copyright (C) 2026 Daniel Breyer | all | `LICENSE` |
| JUCE (modules juce_core, juce_events, juce_data_structures, juce_graphics, juce_gui_basics, juce_gui_extra, juce_audio_basics, juce_audio_devices, juce_audio_formats, juce_audio_processors, juce_audio_processors_headless, juce_audio_utils, juce_audio_plugin_client) | 8.0.15 (commit 91ad83ae) | AGPL-3.0-only (JUCE is dual-licensed AGPLv3 / commercial; used here under the AGPLv3) | Copyright (c) Raw Material Software Limited | all | `licenses/AGPL-3.0.txt` |
| Steinberg VST 3 SDK (base, pluginterfaces, public.sdk; two lines changed by JUCE) | 3.8.0 | MIT | Copyright (c) 2025, Steinberg Media Technologies GmbH | VST 3 (macOS, Windows) | below; `licenses/MIT-VST3-SDK.txt` |
| Apple AudioUnitSDK (two changes by JUCE, listed in its `JUCE CHANGES.txt`) | as bundled in JUCE 8.0.15 | Apache-2.0 | © 2000-2021 Apple Inc. | AU (macOS) | `licenses/Apache-2.0.txt` |
| zlib (minor changes by JUCE) | 1.3.1 | Zlib | (C) 1995-2022 Jean-loup Gailly and Mark Adler | all | below; `licenses/Zlib.txt` |
| libpng | 1.6.37 | libpng-2.0 | Copyright (c) 1995-2019 The PNG Reference Library Authors, and others listed in the licence | all | below; `licenses/libpng.txt` |
| IJG libjpeg (changes by JUCE) | 9f | IJG | Copyright (C) 1991-2024, Thomas G. Lane, Guido Vollbeding | all | below; `licenses/IJG-libjpeg.txt` |
| HarfBuzz | 10.1.0 | MIT-Modern-Variant ("Old MIT") | Copyright © 2010-2022 Google, Inc., and the other holders listed in its COPYING | all | below; `licenses/HarfBuzz-COPYING.txt` |
| SheenBidi (include paths changed by JUCE) | 2.9.0 | Apache-2.0 | Copyright (C) 2014-2025 Muhammad Tayyab Akram | all | `licenses/Apache-2.0.txt` |
| PreSonus plug-in extensions (interface header) | as bundled in JUCE 8.0.15 | public domain | Written and placed in the public domain by PreSonus Software Ltd. | VST 3 | none needed |
| Microsoft WebView2 SDK: WebView2LoaderStatic.lib, linked statically | 1.0.2903.40 | BSD-3-Clause (Microsoft's text) | Copyright (C) Microsoft Corporation | VST 3 (Windows) | below; `licenses/WebView2-SDK-LICENSE.txt` |
| Bricolage Grotesque, latin subset, weight 200-800 (Google Fonts build; no Reserved Font Name) | 1.001 | OFL-1.1 | Copyright 2022 The Bricolage Grotesque Project Authors (https://github.com/ateliertriay/bricolage). Designer: Mathieu Triay | all, and the web version | `licenses/OFL-1.1-BricolageGrotesque.txt` |
| Figtree, latin subset, weight 300-900 (Google Fonts build; no Reserved Font Name) | 2.002 | OFL-1.1 | Copyright 2022 The Figtree Project Authors (https://github.com/erikdkennedy/figtree). Designer: Erik Kennedy | all, and the web version | `licenses/OFL-1.1-Figtree.txt` |

Libraries of the operating system and the compiler (Apple's frameworks and WKWebView on macOS; Windows, the
WebView2 Runtime and the statically linked Microsoft C++ runtime on Windows) are System Libraries in the sense of
GPLv3 section 1 and are not listed.

## Not in the binaries

JUCE carries more third-party code than the plugin uses. These are not compiled in, because the plugin does not
use their modules or platforms: CHOC and QuickJS (juce_javascript), GLEW/Mesa/Khronos (juce_opengl), Box2D,
Oboe (Android), LV2 SDK, AAX SDK, ASIO SDK. FLAC 1.4.3 and Ogg Vorbis 1.3.7 (juce_audio_formats, BSD-3-Clause,
Xiph.Org Foundation) are not used by the plugin; the Mac binaries contain neither.

## Statements the licences ask for

This software is based in part on the work of the Independent JPEG Group.

VST® is a registered trademark of Steinberg Media Technologies GmbH.

## Notices reproduced as their licences require

### Steinberg VST 3 SDK 3.8.0 (MIT)

```text
//-----------------------------------------------------------------------------
MIT License

Copyright (c) 2025, Steinberg Media Technologies GmbH

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

//---------------------------------------------------------------------------------
```

### zlib 1.3.1

```text
The following notice was included with the original zlib distribution.
It applies to all files within this directory.

Minor modifications to some source files have been made, as described in the
accompanying JUCE_CHANGES.txt.

================================================================================

Copyright notice:

 (C) 1995-2022 Jean-loup Gailly and Mark Adler

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.

  Jean-loup Gailly        Mark Adler
  jloup@gzip.org          madler@alumni.caltech.edu
```

### libpng 1.6.37

```text
COPYRIGHT NOTICE, DISCLAIMER, and LICENSE
=========================================

PNG Reference Library License version 2
---------------------------------------

 * Copyright (c) 1995-2019 The PNG Reference Library Authors.
 * Copyright (c) 2018-2019 Cosmin Truta.
 * Copyright (c) 2000-2002, 2004, 2006-2018 Glenn Randers-Pehrson.
 * Copyright (c) 1996-1997 Andreas Dilger.
 * Copyright (c) 1995-1996 Guy Eric Schalnat, Group 42, Inc.

The software is supplied "as is", without warranty of any kind,
express or implied, including, without limitation, the warranties
of merchantability, fitness for a particular purpose, title, and
non-infringement.  In no event shall the Copyright owners, or
anyone distributing the software, be liable for any damages or
other liability, whether in contract, tort or otherwise, arising
from, out of, or in connection with the software, or the use or
other dealings in the software, even if advised of the possibility
of such damage.

Permission is hereby granted to use, copy, modify, and distribute
this software, or portions hereof, for any purpose, without fee,
subject to the following restrictions:

 1. The origin of this software must not be misrepresented; you
    must not claim that you wrote the original software.  If you
    use this software in a product, an acknowledgment in the product
    documentation would be appreciated, but is not required.

 2. Altered source versions must be plainly marked as such, and must
    not be misrepresented as being the original software.

 3. This Copyright notice may not be removed or altered from any
    source or altered source distribution.


PNG Reference Library License version 1 (for libpng 0.5 through 1.6.35)
-----------------------------------------------------------------------

libpng versions 1.0.7, July 1, 2000, through 1.6.35, July 15, 2018 are
Copyright (c) 2000-2002, 2004, 2006-2018 Glenn Randers-Pehrson, are
derived from libpng-1.0.6, and are distributed according to the same
disclaimer and license as libpng-1.0.6 with the following individuals
added to the list of Contributing Authors:

    Simon-Pierre Cadieux
    Eric S. Raymond
    Mans Rullgard
    Cosmin Truta
    Gilles Vollant
    James Yu
    Mandar Sahastrabuddhe
    Google Inc.
    Vadim Barkov

and with the following additions to the disclaimer:

    There is no warranty against interference with your enjoyment of
    the library or against infringement.  There is no warranty that our
    efforts or the library will fulfill any of your particular purposes
    or needs.  This library is provided with all faults, and the entire
    risk of satisfactory quality, performance, accuracy, and effort is
    with the user.

Some files in the "contrib" directory and some configure-generated
files that are distributed with libpng have other copyright owners, and
are released under other open source licenses.

libpng versions 0.97, January 1998, through 1.0.6, March 20, 2000, are
Copyright (c) 1998-2000 Glenn Randers-Pehrson, are derived from
libpng-0.96, and are distributed according to the same disclaimer and
license as libpng-0.96, with the following individuals added to the
list of Contributing Authors:

    Tom Lane
    Glenn Randers-Pehrson
    Willem van Schaik

libpng versions 0.89, June 1996, through 0.96, May 1997, are
Copyright (c) 1996-1997 Andreas Dilger, are derived from libpng-0.88,
and are distributed according to the same disclaimer and license as
libpng-0.88, with the following individuals added to the list of
Contributing Authors:

    John Bowler
    Kevin Bracey
    Sam Bushell
    Magnus Holmgren
    Greg Roelofs
    Tom Tanner

Some files in the "scripts" directory have other copyright owners,
but are released under this license.

libpng versions 0.5, May 1995, through 0.88, January 1996, are
Copyright (c) 1995-1996 Guy Eric Schalnat, Group 42, Inc.

For the purposes of this copyright and license, "Contributing Authors"
is defined as the following set of individuals:

    Andreas Dilger
    Dave Martindale
    Guy Eric Schalnat
    Paul Schmidt
    Tim Wegner

The PNG Reference Library is supplied "AS IS".  The Contributing
Authors and Group 42, Inc. disclaim all warranties, expressed or
implied, including, without limitation, the warranties of
merchantability and of fitness for any purpose.  The Contributing
Authors and Group 42, Inc. assume no liability for direct, indirect,
incidental, special, exemplary, or consequential damages, which may
result from the use of the PNG Reference Library, even if advised of
the possibility of such damage.

Permission is hereby granted to use, copy, modify, and distribute this
source code, or portions hereof, for any purpose, without fee, subject
to the following restrictions:

 1. The origin of this source code must not be misrepresented.

 2. Altered versions must be plainly marked as such and must not
    be misrepresented as being the original source.

 3. This Copyright notice may not be removed or altered from any
    source or altered source distribution.

The Contributing Authors and Group 42, Inc. specifically permit,
without fee, and encourage the use of this source code as a component
to supporting the PNG file format in commercial products.  If you use
this source code in a product, acknowledgment is not required but would
be appreciated.
```

### IJG libjpeg 9f (the LEGAL ISSUES section of its README)

```text
LEGAL ISSUES        Copyright, lack of warranty, terms of distribution.
REFERENCES          Where to learn more about JPEG.
LEGAL ISSUES
============

In plain English:

1. We don't promise that this software works.  (But if you find any bugs,
   please let us know!)
2. You can use this software for whatever you want.  You don't have to pay us.
3. You may not pretend that you wrote this software.  If you use it in a
   program, you must acknowledge somewhere in your documentation that
   you've used the IJG code.

In legalese:

The authors make NO WARRANTY or representation, either express or implied,
with respect to this software, its quality, accuracy, merchantability, or
fitness for a particular purpose.  This software is provided "AS IS", and you,
its user, assume the entire risk as to its quality and accuracy.

This software is copyright (C) 1991-2024, Thomas G. Lane, Guido Vollbeding.
All Rights Reserved except as specified below.

Permission is hereby granted to use, copy, modify, and distribute this
software (or portions thereof) for any purpose, without fee, subject to these
conditions:
(1) If any part of the source code for this software is distributed, then this
README file must be included, with this copyright and no-warranty notice
unaltered; and any additions, deletions, or changes to the original files
must be clearly indicated in accompanying documentation.
(2) If only executable code is distributed, then the accompanying
documentation must state that "this software is based in part on the work of
the Independent JPEG Group".
(3) Permission for use of this software is granted only if the user accepts
full responsibility for any undesirable consequences; the authors accept
NO LIABILITY for damages of any kind.

These conditions apply to any software derived from or based on the IJG code,
not just to the unmodified library.  If you use our work, you ought to
acknowledge us.

Permission is NOT granted for the use of any IJG author's name or company name
in advertising or publicity relating to this software or products derived from
it.  This software may be referred to only as "the Independent JPEG Group's
software".

We specifically permit and encourage the use of this software as the basis of
commercial products, provided that all warranty or liability claims are
assumed by the product vendor.


The Unix configuration script "configure" was produced with GNU Autoconf.
It is copyright by the Free Software Foundation but is freely distributable.
The same holds for its supporting scripts (config.guess, config.sub,
ltmain.sh).  Another support script, install-sh, is copyright by X Consortium
but is also freely distributable.
```

### HarfBuzz 10.1.0

```text
HarfBuzz is licensed under the so-called "Old MIT" license.  Details follow.
For parts of HarfBuzz that are licensed under different licenses see individual
files names COPYING in subdirectories where applicable.

Copyright © 2010-2022  Google, Inc.
Copyright © 2015-2020  Ebrahim Byagowi
Copyright © 2019,2020  Facebook, Inc.
Copyright © 2012,2015  Mozilla Foundation
Copyright © 2011  Codethink Limited
Copyright © 2008,2010  Nokia Corporation and/or its subsidiary(-ies)
Copyright © 2009  Keith Stribley
Copyright © 2011  Martin Hosken and SIL International
Copyright © 2007  Chris Wilson
Copyright © 2005,2006,2020,2021,2022,2023  Behdad Esfahbod
Copyright © 2004,2007,2008,2009,2010,2013,2021,2022,2023  Red Hat, Inc.
Copyright © 1998-2005  David Turner and Werner Lemberg
Copyright © 2016  Igalia S.L.
Copyright © 2022  Matthias Clasen
Copyright © 2018,2021  Khaled Hosny
Copyright © 2018,2019,2020  Adobe, Inc
Copyright © 2013-2015  Alexei Podtelezhnikov

For full copyright notices consult the individual files in the package.


Permission is hereby granted, without written agreement and without
license or royalty fees, to use, copy, modify, and distribute this
software and its documentation for any purpose, provided that the
above copyright notice and the following two paragraphs appear in
all copies of this software.

IN NO EVENT SHALL THE COPYRIGHT HOLDER BE LIABLE TO ANY PARTY FOR
DIRECT, INDIRECT, SPECIAL, INCIDENTAL, OR CONSEQUENTIAL DAMAGES
ARISING OUT OF THE USE OF THIS SOFTWARE AND ITS DOCUMENTATION, EVEN
IF THE COPYRIGHT HOLDER HAS BEEN ADVISED OF THE POSSIBILITY OF SUCH
DAMAGE.

THE COPYRIGHT HOLDER SPECIFICALLY DISCLAIMS ANY WARRANTIES, INCLUDING,
BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND
FITNESS FOR A PARTICULAR PURPOSE.  THE SOFTWARE PROVIDED HEREUNDER IS
ON AN "AS IS" BASIS, AND THE COPYRIGHT HOLDER HAS NO OBLIGATION TO
PROVIDE MAINTENANCE, SUPPORT, UPDATES, ENHANCEMENTS, OR MODIFICATIONS.
```

### Microsoft WebView2 SDK 1.0.2903.40 (Windows build only)

```text
Copyright (C) Microsoft Corporation. All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

   * Redistributions of source code must retain the above copyright
notice, this list of conditions and the following disclaimer.
   * Redistributions in binary form must reproduce the above
copyright notice, this list of conditions and the following disclaimer
in the documentation and/or other materials provided with the
distribution.
   * The name of Microsoft Corporation, or the names of its contributors 
may not be used to endorse or promote products derived from this
software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

The Apache-2.0 (AudioUnitSDK, SheenBidi), AGPL-3.0 (JUCE) and OFL-1.1 (fonts) texts are too long to repeat
here; they are in `licenses/`. None of the Apache-2.0 components ships a NOTICE file.
