# Licence

This repository contains two kinds of code.

## DSP core, tests and tools: MIT

Everything in `src/dsp/`, `tests/` and `tools/` has no dependencies and is
released under the MIT licence:

Copyright (c) 2026 cumauler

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

## Plug-in wrapper: AGPLv3

The code in `src/plugin/` links against the JUCE framework, which is used here
under its open-source option, the GNU Affero General Public License v3. The
plug-in wrapper and any plug-in binaries built from this repository are
therefore licensed under the AGPLv3:
https://www.gnu.org/licenses/agpl-3.0.html

JUCE itself is not included in this repository; the build downloads it.
