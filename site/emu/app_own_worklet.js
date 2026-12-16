// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 Rodrigo Caffo
// Real browser entropy & on-demand New Song composer hook for the BM-1 emulator.
globalThis.fm1App = {
  message(fm1, m) {
    if (m && m.cmd === "new_song" && fm1.ex && fm1.ex.bm_web_seed) {
      fm1.ex.bm_web_seed(m.seed >>> 0);
    }
  },
};
