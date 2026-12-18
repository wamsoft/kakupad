import { defineHostConfig } from "@pocketjs/framework/host-config";

// Editor chrome (top bar, status bar, find/replace box). The logical screen is the
// contract's maximum; the root box is sized to the window (state width / height).
export default defineHostConfig({
  host: "../host/pocket.host.json",
  app: {
    id: "jp.wamsoft.kakupad",
    title: "kakupad",
    version: "0.1.0",
    entry: "main.tsx",
    output: "kakupad",
    framework: "solid",
    viewport: { fixed: { logical: [3840, 2160], presentation: "native" } },
    features: ["text.glyphs.baked", "input.buttons", "input.pointer", "input.scroll"],
  },
});
