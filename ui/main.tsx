// kakupad chrome: top bar, status bar, the find / replace box and the settings dialog. The text area is
// drawn by the app (C++) between the bars; nothing is placed there so it takes no hits.
// The app sends the whole state as {"type":"state","value":State}; the UI answers
// with one Command per action. Text fields are edited by the app (it receives the
// SDL text / IME events) and come back in the state.
// Classes must be string literals: the UI compiler collects them from literals.
import { createSignal, createEffect, Show, For, Index } from "solid-js";
import { mount } from "@pocketjs/framework/solid";
import { Text, View } from "@pocketjs/framework/solid/components";
import { connectOverlay } from "@pocketjs/framework/overlay-host";
import { onScroll } from "@pocketjs/framework/input";

// UI language: the app resolves the setting ("auto" follows the OS) and sends "ja" or "en"
const [lang, setLang] = createSignal("ja");
const tr = (ja: string, en: string) => (lang() === "en" ? en : ja);

type Find = {
  open: boolean; replace: boolean; query: string; replacement: string; preedit: string;
  field: string;          // "query" | "replace" | "" (the editor has focus)
  count: number; current: number;
  caseSensitive: boolean; regex: boolean; wholeWord: boolean; error: string;
};

// keep in sync with src/settings.hpp
type Settings = {
  editorFontSize: number; editorLineHeight: number; tabWidth: number; insertSpaces: boolean; autoIndent: boolean;
  coalesceTyping: boolean; lineNumbers: boolean; highlightLine: boolean; wheelLines: number; wrapCode: boolean; codeColors: boolean; wrapProse: boolean; previewFontSize: number; previewVertical: boolean;
  autoEnglish: boolean; verticalQuotes: boolean; tcyDigits: number; uprightCapitals: number; dpiScale: boolean;
  uiLanguage: string;   // "auto" | "ja" | "en"
  pagePaper: string; pageVertical: boolean; pageFontSize: number; pageMargin: number; pageColumns: number;
  pageHeader: boolean; pageFolio: boolean;
};

type State = {
  width: number; height: number; top: number; bottom: number;
  title: string; modified: boolean; canUndo: boolean; canRedo: boolean;
  line: number; column: number; carets: number; selected: number;
  newline: string; encoding: string; status: string;
  find: Find;
  editorWidth: number; mode: string; modeLabel: string; codeLanguage: string; codeLanguageLabel: string; langChoice: string; langAuto: string;
  encPickerOpen: boolean; encodingKey: string; canReopen: boolean;
  langPickerOpen: boolean; languages: { key: string; label: string }[]; hasPreview: boolean; preview: boolean; vertical: boolean; canVertical: boolean;
  pdfOpen: boolean; helpOpen: boolean; pdfFit: string; pageMarkdown: boolean; pageCount: number;
  wrap: boolean;
  lang: string;
  settingsOpen: boolean; settingsTab: string; settings: Settings; settingsPath: string; version: string; dpiLocked: boolean;
};

type Command =
  | { type: "open" } | { type: "save" } | { type: "saveAs" }
  | { type: "undo" } | { type: "redo" }
  | { type: "find"; open: boolean; replace?: boolean }
  | { type: "findField"; field: string }
  | { type: "findStep"; back: boolean }
  | { type: "findOption"; key: string }
  | { type: "replaceOne" } | { type: "replaceAll" }
  | { type: "focusEditor" }
  | { type: "preview" } | { type: "vertical" } | { type: "mode" } | { type: "wrap" } | { type: "pdf"; open: boolean } | { type: "pdfSave" } | { type: "help"; open: boolean } | { type: "langPicker"; open: boolean } | { type: "encPicker"; open: boolean } | { type: "reopenEncoding"; value: string } | { type: "saveEncoding"; value: string } | { type: "language"; value: string } | { type: "pdfFit"; fit: string }
  | { type: "settings"; open: boolean }
  | { type: "settingsTab"; tab: string }
  | { type: "setting"; key: string; value?: number | boolean | string };

const initial: State = {
  width: 1100, height: 720, top: 40, bottom: 26,
  title: "", modified: false, canUndo: false, canRedo: false,
  line: 1, column: 1, carets: 1, selected: 0, newline: "LF", encoding: "UTF-8", status: "",
  find: { open: false, replace: false, query: "", replacement: "", preedit: "", field: "", count: 0, current: -1,
          caseSensitive: false, regex: false, wholeWord: false, error: "" },
  editorWidth: 1100, mode: "code", modeLabel: "", codeLanguage: "", codeLanguageLabel: "", langChoice: "auto", langAuto: "", langPickerOpen: false, encPickerOpen: false, encodingKey: "utf-8", canReopen: false, languages: [], hasPreview: false, preview: false, vertical: false, canVertical: true, pdfOpen: false, helpOpen: false, pdfFit: "page", pageMarkdown: false, pageCount: 0, wrap: false,
  lang: "ja", settingsOpen: false, settingsTab: "editor", settingsPath: "", version: "", dpiLocked: false,
  settings: { editorFontSize: 15, editorLineHeight: 1.5, tabWidth: 4, insertSpaces: false, autoIndent: true,
              coalesceTyping: true, lineNumbers: true, highlightLine: true, wheelLines: 3, wrapCode: false, codeColors: true, wrapProse: true, previewFontSize: 16, previewVertical: false, autoEnglish: true,
              verticalQuotes: true, tcyDigits: 2, uprightCapitals: 0, dpiScale: true, uiLanguage: "auto",
              pagePaper: "A5", pageVertical: false, pageFontSize: 10.5, pageMargin: 0, pageColumns: 1, pageHeader: true, pageFolio: true },
};

// keep in sync with src/app.cpp (kFindW, kFindRowH, kFindMargin)
const FIND_W = 520, FIND_ROW_H = 40, FIND_MARGIN = 8;

function BarButton(props: { label: string; enabled?: boolean; onPress: () => void }) {
  return (
    <View
      class={props.enabled === false
        ? "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-700"
        : "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-600 focus:bg-slate-500 active:bg-sky-700"}
      focusable
      onPress={() => { if (props.enabled !== false) props.onPress(); }}
    >
      <Text class={props.enabled === false ? "text-sm text-slate-500" : "text-sm text-white"}>{props.label}</Text>
    </View>
  );
}

function BarToggle(props: { label: string; active: boolean; enabled?: boolean; onPress: () => void }) {
  return (
    <View
      class={props.enabled === false
        ? "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-700"
        : props.active
          ? "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-sky-600 focus:bg-sky-500 active:bg-sky-700"
          : "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-600 focus:bg-slate-500 active:bg-sky-700"}
      focusable
      onPress={() => { if (props.enabled !== false) props.onPress(); }}
    >
      <Text class={props.enabled === false ? "text-sm text-slate-500" : "text-sm text-white"}>{props.label}</Text>
    </View>
  );
}

function Toggle(props: { label: string; active: boolean; onPress: () => void }) {
  return (
    <View
      class={props.active
        ? "h-[28] min-w-[30] px-2 shrink-0 rounded-md items-center justify-center bg-sky-600 focus:bg-sky-500"
        : "h-[28] min-w-[30] px-2 shrink-0 rounded-md items-center justify-center bg-slate-600 focus:bg-slate-500 active:bg-sky-700"}
      focusable
      onPress={props.onPress}
    >
      <Text class="text-sm text-white">{props.label}</Text>
    </View>
  );
}

/** A text field whose content, IME preedit and caret come from the app. */
function Field(props: { text: string; preedit: string; focused: boolean; placeholder: string; onPress: () => void }) {
  return (
    <View
      class={props.focused
        ? "flex-1 min-w-0 h-[28] flex-row items-center px-2 rounded-md bg-white overflow-hidden"
        : "flex-1 min-w-0 h-[28] flex-row items-center px-2 rounded-md bg-slate-200 overflow-hidden"}
      focusable
      onPress={props.onPress}
    >
      <Show when={props.text === "" && props.preedit === ""}>
        <Text class="text-sm text-slate-400">{props.placeholder}</Text>
      </Show>
      <Text class="text-sm text-slate-900">{props.text}</Text>
      <Show when={props.focused}>
        <Text class="text-sm text-sky-700 font-bold">{props.preedit}</Text>
        <Text class="text-sm text-sky-600">▏</Text>
      </Show>
    </View>
  );
}

function FindBox(props: { s: () => State; send: (c: Command) => void }) {
  const s = props.s;
  const f = () => s().find;
  const w = () => Math.min(FIND_W, s().editorWidth - 2 * FIND_MARGIN);
  const count = () =>
    f().error !== "" ? tr("エラー", "error") : f().query === "" ? "" : f().count === 0 ? tr("なし", "none") : (f().current + 1) + " / " + f().count;
  return (
    <View
      class="absolute flex-col rounded-lg bg-slate-700 overflow-hidden pt-1"
      style={{ width: w(), height: FIND_ROW_H * (f().replace ? 2 : 1) + 8, insetL: s().editorWidth - FIND_MARGIN - w(), insetT: s().top + FIND_MARGIN }}
    >
      <View class="h-[40] shrink-0 flex-row items-center gap-1 px-2">
        <Toggle label={f().replace ? "▼" : "▶"} active={false} onPress={() => props.send({ type: "findOption", key: "replace" })} />
        <Field text={f().query} preedit={f().field === "query" ? f().preedit : ""} focused={f().field === "query"}
               placeholder={tr("検索", "Find")} onPress={() => props.send({ type: "findField", field: "query" })} />
        <View class="w-[60] shrink-0 items-center justify-center">
          <Text class="text-xs text-slate-200">{count()}</Text>
        </View>
        <Toggle label="Aa" active={f().caseSensitive} onPress={() => props.send({ type: "findOption", key: "case" })} />
        <Toggle label="W" active={f().wholeWord} onPress={() => props.send({ type: "findOption", key: "word" })} />
        <Toggle label=".*" active={f().regex} onPress={() => props.send({ type: "findOption", key: "regex" })} />
        <Toggle label="↑" active={false} onPress={() => props.send({ type: "findStep", back: true })} />
        <Toggle label="↓" active={false} onPress={() => props.send({ type: "findStep", back: false })} />
        <Toggle label="×" active={false} onPress={() => props.send({ type: "find", open: false })} />
      </View>
      <Show when={f().replace}>
        <View class="h-[40] shrink-0 flex-row items-center gap-1 px-2">
          <View class="w-[30] shrink-0" />
          <Field text={f().replacement} preedit={f().field === "replace" ? f().preedit : ""} focused={f().field === "replace"}
                 placeholder={tr("置換", "Replace")} onPress={() => props.send({ type: "findField", field: "replace" })} />
          <BarButton label={tr("置換", "Replace")} onPress={() => props.send({ type: "replaceOne" })} />
          <BarButton label={tr("すべて置換", "Replace all")} onPress={() => props.send({ type: "replaceAll" })} />
        </View>
      </Show>
    </View>
  );
}

// ---- settings ----------------------------------------------------------------------

/** One setting: a label, an optional note, and its control on the right. */
function Row(props: { label: string; note?: string; children: any }) {
  return (
    <View class="flex-row items-center gap-3 min-h-[36]">
      <View class="flex-1 flex-col">
        <Text class="text-sm text-slate-800">{props.label}</Text>
        <Show when={props.note}>
          <Text class="text-xs text-slate-500">{props.note}</Text>
        </Show>
      </View>
      {props.children}
    </View>
  );
}

/** Pick one of a few values. */
function Choice<T>(props: { options: { label: string; value: T }[]; value: T; enabled?: boolean; onPick: (v: T) => void }) {
  return (
    <View class="flex-row gap-1 shrink-0">
      <For each={props.options}>
        {(o) => (
          <View
            class={props.enabled === false
              ? "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-100"
              : o.value === props.value
                ? "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-sky-600 focus:bg-sky-500"
                : "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"}
            focusable
            onPress={() => { if (props.enabled !== false) props.onPick(o.value); }}
          >
            <Text class={props.enabled === false ? "text-sm text-slate-400"
                         : o.value === props.value ? "text-sm text-white" : "text-sm text-slate-800"}>{o.label}</Text>
          </View>
        )}
      </For>
    </View>
  );
}

/** A number with − / + buttons; zeroLabel replaces 0 (e.g. "off"). */
function Stepper(props: { value: number; zeroLabel?: string; unit?: string; decimals?: number; onStep: (d: number) => void }) {
  const num = () => (props.decimals ? props.value.toFixed(props.decimals) : String(props.value));
  const text = () => (props.value === 0 && props.zeroLabel ? props.zeroLabel : num() + (props.unit ?? ""));
  return (
    <View class="flex-row items-center gap-1 shrink-0">
      <View class="h-[28] w-[32] rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"
            focusable onPress={() => props.onStep(-1)}>
        <Text class="text-sm text-slate-800">−</Text>
      </View>
      <View class="h-[28] w-[64] items-center justify-center">
        <Text class="text-sm text-slate-900">{text()}</Text>
      </View>
      <View class="h-[28] w-[32] rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"
            focusable onPress={() => props.onStep(1)}>
        <Text class="text-sm text-slate-800">+</Text>
      </View>
    </View>
  );
}

const PANEL_W = 600, PANEL_H = 720;
const TABS = () => [{ key: "editor", label: tr("エディタ", "Editor") }, { key: "viewer", label: tr("ビューワー", "Viewer") },
                    { key: "system", label: tr("システム", "System") }];

function Section(props: { title: string; first?: boolean }) {
  return <Text class={props.first ? "text-xs text-slate-500 font-bold" : "text-xs text-slate-500 font-bold mt-3"}>{props.title}</Text>;
}

function SettingsDialog(props: { s: () => State; send: (c: Command) => void }) {
  const s = props.s;
  const st = () => s().settings;
  const tab = () => s().settingsTab;
  const set = (key: string) => (value: number | boolean | string) => props.send({ type: "setting", key, value });
  const close = () => props.send({ type: "settings", open: false });
  const yesNo = () => [{ label: tr("する", "On"), value: true }, { label: tr("しない", "Off"), value: false }];
  const off = () => tr("しない", "Off");
  // a short window: the panel fits it and the page below the tabs scrolls with the wheel
  const panelH = () => Math.min(PANEL_H, s().height - 16);
  const [scroll, setScroll] = createSignal(0);
  const maxScroll = () => Math.max(0, PANEL_H - panelH());
  onScroll((e) => {
    if (!s().settingsOpen) return false;
    setScroll(Math.min(Math.max(0, scroll() + e.dy), maxScroll()));
    return true;
  });
  createEffect(() => setScroll(Math.min(scroll(), maxScroll())));
  createEffect(() => { tab(); setScroll(0); });
  return (
    <View class="absolute left-0 top-0" style={{ width: s().width, height: s().height }}>
      {/* pressing outside closes it */}
      <View class="absolute left-0 top-0 bg-slate-900" style={{ width: s().width, height: s().height, opacity: 0.35 }}
            focusable onPress={close} />
      <View
        class="absolute flex-col rounded-lg bg-white overflow-hidden"
        style={{
          width: Math.min(PANEL_W, s().width - 16), height: panelH(),
          insetL: Math.max(8, (s().width - PANEL_W) / 2), insetT: Math.max(8, (s().height - panelH()) / 2),
        }}
      >
        {/* title and tabs */}
        <View class="flex-col shrink-0 px-5 pt-4 bg-slate-100">
          <View class="flex-row items-center">
            <Text class="text-lg text-slate-900 font-bold">{tr("設定", "Settings")}</Text>
            <View class="flex-1" />
            <View class="h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-700 focus:bg-slate-600 active:bg-sky-700"
                  focusable onPress={close}>
              <Text class="text-sm text-white">{tr("閉じる", "Close")}</Text>
            </View>
          </View>
          <View class="flex-row gap-1 mt-3 pb-2">
            <For each={TABS()}>
              {(t) => (
                <View
                  class={t.key === tab()
                    ? "h-[34] px-4 shrink-0 rounded-md items-center justify-center bg-white"
                    : "h-[34] px-4 shrink-0 rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"}
                  focusable
                  onPress={() => props.send({ type: "settingsTab", tab: t.key })}
                >
                  <Text class={t.key === tab() ? "text-sm text-sky-700 font-bold" : "text-sm text-slate-600"}>{t.label}</Text>
                </View>
              )}
            </For>
          </View>
        </View>
        {/* the page */}
        <View class="flex-1 min-h-0 overflow-hidden">
          <View class="flex-col gap-2 px-5 pt-4 pb-5" style={{ width: Math.min(PANEL_W, s().width - 16), marginT: -scroll() }}>
            <Show when={tab() === "editor"}>
              <Section title={tr("表示", "Display")} first />
              <Row label={tr("文字の大きさ", "Font size")}>
                <Stepper value={st().editorFontSize} unit=" pt" onStep={set("editorFontSize")} />
              </Row>
              <Row label={tr("行の高さ", "Line height")} note={tr("文字の大きさに対する倍率", "Times the font size")}>
                <Stepper value={st().editorLineHeight} decimals={1} onStep={set("editorLineHeight")} />
              </Row>
              <Row label={tr("行番号を表示する", "Show line numbers")}>
                <Choice options={yesNo()} value={st().lineNumbers} onPick={set("lineNumbers")} />
              </Row>
              <Row label={tr("カーソルの行を強調する", "Highlight the caret's row")}>
                <Choice options={yesNo()} value={st().highlightLine} onPick={set("highlightLine")} />
              </Row>
              <Section title={tr("入力", "Typing")} />
              <Row label={tr("タブ幅", "Tab width")} note={tr("タブの幅と、1 段のインデントの幅", "Tab stops, and one indent level")}>
                <Stepper value={st().tabWidth} unit={tr(" 桁", " columns")} onStep={set("tabWidth")} />
              </Row>
              <Row label={tr("Tab キーで入れるもの", "Tab key inserts")}>
                <Choice options={[{ label: tr("タブ文字", "Tab"), value: false }, { label: tr("空白", "Spaces"), value: true }]}
                        value={st().insertSpaces} onPick={set("insertSpaces")} />
              </Row>
              <Row label={tr("自動インデント", "Auto indent")} note={tr("改行すると前の行の字下げを引き継ぎます", "A new line keeps the previous line's indent")}>
                <Choice options={yesNo()} value={st().autoIndent} onPick={set("autoIndent")} />
              </Row>
              <Row label={tr("続けて打った文字をまとめて元に戻す", "Undo typing in runs")}
                   note={tr("しないときは 1 回の入力ごとに戻します", "Off: undo takes back one input at a time")}>
                <Choice options={yesNo()} value={st().coalesceTyping} onPick={set("coalesceTyping")} />
              </Row>
              <Row label={tr("コードの色付け", "Colour code")} note={tr("言語はファイル名の拡張子から決めます", "The language comes from the file name")}>
                <Choice options={yesNo()} value={st().codeColors} onPick={set("codeColors")} />
              </Row>
              <Section title={tr("折り返しとスクロール", "Wrapping and scrolling")} />
              <Row label={tr("コードモードで折り返す", "Wrap in code mode")} note={tr("Alt+Z でその場で切り替えられます", "Alt+Z toggles it for now")}>
                <Choice options={yesNo()} value={st().wrapCode} onPick={set("wrapCode")} />
              </Row>
              <Row label={tr("文章・Markdown モードで折り返す", "Wrap in prose and Markdown mode")}>
                <Choice options={yesNo()} value={st().wrapProse} onPick={set("wrapProse")} />
              </Row>
              <Row label={tr("ホイール 1 目盛りで進む行数", "Rows per wheel notch")}>
                <Stepper value={st().wheelLines} unit={tr(" 行", " rows")} onStep={set("wheelLines")} />
              </Row>
            </Show>

            <Show when={tab() === "viewer"}>
              <Section title={tr("プレビュー", "Preview")} first />
              <Row label={tr("文字の大きさ", "Font size")}>
                <Stepper value={st().previewFontSize} unit=" pt" onStep={set("previewFontSize")} />
              </Row>
              <Row label={tr("書字方向", "Writing direction")}>
                <Choice options={[{ label: tr("横書き", "Horizontal"), value: false }, { label: tr("縦書き", "Vertical"), value: true }]}
                        value={st().previewVertical} onPick={set("previewVertical")} />
              </Row>
              <Row label={tr("英字を英語として組む", "Set Latin text as English")}
                   note={tr("記法で言語を指定した部分はその言語で組みます", "Text marked with a language uses that language")}>
                <Choice options={yesNo()} value={st().autoEnglish} onPick={set("autoEnglish")} />
              </Row>
              <Section title={tr("縦書きの組み方", "Vertical setting")} />
              <Row label={tr("日本語の “ ” をちょんちょん括弧にする", "Set Japanese “ ” as vertical quotes")}
                   note={tr("縦書き用の引用符で組みます", "Uses the quotes made for vertical text")}>
                <Choice options={yesNo()} value={st().verticalQuotes} onPick={set("verticalQuotes")} />
              </Row>
              <Row label={tr("縦中横にする数字", "Upright digits (tate-chu-yoko)")}
                   note={tr("この桁数までの半角数字を 1 字分に収めます", "Numbers up to this many digits fit in one character")}>
                <Stepper value={st().tcyDigits} zeroLabel={off()} unit={tr(" 桁", " digits")} onStep={set("tcyDigits")} />
              </Row>
              <Row label={tr("立てる大文字の略語", "Upright capital abbreviations")}
                   note={tr("PDF・OS のような略語を 1 字ずつ立てます", "Abbreviations like PDF or OS stand letter by letter")}>
                <Stepper value={st().uprightCapitals} zeroLabel={off()} unit={tr(" 字", " letters")} onStep={set("uprightCapitals")} />
              </Row>
            </Show>

            <Show when={tab() === "system"}>
              <Section title={tr("言語と画面", "Language and display")} first />
              <Row label={tr("表示の言語", "Language")}>
                <Choice options={[{ label: tr("OS に合わせる", "System"), value: "auto" }, { label: "日本語", value: "ja" },
                                  { label: "English", value: "en" }]}
                        value={st().uiLanguage} onPick={set("uiLanguage")} />
              </Row>
              <Row label={tr("OS の拡大率に合わせる", "Follow the OS display scale")}
                   note={s().dpiLocked ? tr("起動オプションで指定されているため変えられません", "Set by a command-line option")
                                    : tr("変えると画面全体の大きさが変わります", "Changes the size of everything")}>
                <Choice options={yesNo()} value={st().dpiScale} enabled={!s().dpiLocked} onPick={set("dpiScale")} />
              </Row>
              <Section title={tr("この版", "About")} />
              <Text class="text-sm text-slate-700">{"kakupad " + s().version}</Text>
              <Section title={tr("設定ファイル", "Settings file")} />
              <Text class="text-xs text-slate-600">{s().settingsPath}</Text>
              <Row label={tr("すべての設定を既定に戻す", "Reset all settings")}>
                <View class="h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"
                      focusable onPress={() => props.send({ type: "setting", key: "reset" })}>
                  <Text class="text-sm text-slate-800">{tr("既定に戻す", "Reset")}</Text>
                </View>
              </Row>
              <Text class="text-xs text-slate-500 mt-3">{tr("Ctrl+, で開閉、Esc で閉じる", "Ctrl+, opens and closes, Esc closes")}</Text>
            </Show>
          </View>
        </View>
      </View>
    </View>
  );
}

// ---- the code language list, opened from the status bar ----------------------------------

const LANG_COLS = 4, LANG_W = 520;

function LanguagePicker(props: { s: () => State; send: (c: Command) => void }) {
  const s = props.s;
  const pick = (v: string) => props.send({ type: "language", value: v });
  const rows = () => {
    const out: { key: string; label: string }[][] = [];
    const all = s().languages;
    for (let i = 0; i < all.length; i += LANG_COLS) out.push(all.slice(i, i + LANG_COLS));
    return out;
  };
  // Lists made from the app's state use Index, and the labels are functions: the state arrives as new objects
  // every time, so with For (or a label read outside) the buttons would be rebuilt, losing a press in progress.
  const item = (key: () => string, label: () => string, wide?: boolean) => (
    <View class={(key() === s().langChoice
            ? "h-[28] px-2 rounded-md items-center justify-center bg-sky-600 focus:bg-sky-500"
            : "h-[28] px-2 rounded-md items-center justify-center bg-slate-100 focus:bg-slate-200 active:bg-sky-200")}
          style={{ width: wide ? (LANG_W - 32 - 6) / 2 : (LANG_W - 32 - 6 * (LANG_COLS - 1)) / LANG_COLS }}
          focusable onPress={() => pick(key())}>
      <Text class={key() === s().langChoice ? "text-sm text-white" : "text-sm text-slate-800"}>{label()}</Text>
    </View>
  );
  const panelH = () => 84 + rows().length * 34;
  return (
    <View class="absolute left-0 top-0" style={{ width: s().width, height: s().height }}>
      {/* pressing outside closes it. The box is painted, too faintly to see: an unpainted one lets the press through */}
      <View class="absolute left-0 top-0 bg-[#00000001]" style={{ width: s().width, height: s().height }}
            focusable onPress={() => props.send({ type: "langPicker", open: false })} />
      <View class="absolute flex-col rounded-lg bg-white px-4 pt-3 pb-3 gap-[6] border border-slate-300"
            style={{ width: LANG_W, height: panelH(), insetL: Math.max(8, s().width - LANG_W - 8),
                     insetT: Math.max(8, s().height - s().bottom - panelH() - 4) }}>
        <Text class="text-sm text-slate-900 font-bold">{tr("色付けの言語", "Language for colouring")}</Text>
        <View class="flex-row gap-[6]">
          {item(() => "auto", () => tr("自動", "Auto") + (s().langAuto !== "" ? "（" + s().langAuto + "）" : tr("（なし）", " (none)")), true)}
          {item(() => "none", () => tr("色なし", "Plain"), true)}
        </View>
        <Index each={rows()}>
          {(row) => (
            <View class="flex-row gap-[6]">
              <Index each={row()}>{(l) => item(() => l().key, () => l().label)}</Index>
            </View>
          )}
        </Index>
      </View>
    </View>
  );
}

// ---- the encoding list, opened from the status bar ----------------------------------------

const ENC_W = 520;
const ENCODINGS: { key: string; label: string }[] = [
  { key: "utf-8", label: "UTF-8" }, { key: "utf-8-bom", label: "UTF-8 (BOM)" }, { key: "utf-16le", label: "UTF-16 LE" },
  { key: "utf-16be", label: "UTF-16 BE" }, { key: "shift_jis", label: "Shift_JIS" },
];

function EncodingPicker(props: { s: () => State; send: (c: Command) => void }) {
  const s = props.s;
  const cell = (n: number) => (ENC_W - 32 - 6 * (n - 1)) / n;
  const item = (label: string, on: boolean, w: number, press: () => void, enabled = true) => (
    <View class={on ? "h-[28] px-2 rounded-md items-center justify-center bg-sky-600 focus:bg-sky-500"
              : enabled ? "h-[28] px-2 rounded-md items-center justify-center bg-slate-100 focus:bg-slate-200 active:bg-sky-200"
              : "h-[28] px-2 rounded-md items-center justify-center bg-slate-50"}
          style={{ width: w }} focusable={enabled} onPress={() => { if (enabled) press(); }}>
      <Text class={on ? "text-sm text-white" : enabled ? "text-sm text-slate-800" : "text-sm text-slate-400"}>{label}</Text>
    </View>
  );
  // reopening: UTF-8 with and without a BOM read the same, so one button for both
  const reopen = [{ key: "auto", label: tr("自動判定", "Detect") }].concat(ENCODINGS.filter((e) => e.key !== "utf-8-bom"));
  const panelH = 150;
  return (
    <View class="absolute left-0 top-0" style={{ width: s().width, height: s().height }}>
      {/* pressing outside closes it. The box is painted, too faintly to see: an unpainted one lets the press through */}
      <View class="absolute left-0 top-0 bg-[#00000001]" style={{ width: s().width, height: s().height }}
            focusable onPress={() => props.send({ type: "encPicker", open: false })} />
      <View class="absolute flex-col rounded-lg bg-white px-4 pt-3 pb-3 gap-[6] border border-slate-300"
            style={{ width: ENC_W, height: panelH, insetL: Math.max(8, s().width - ENC_W - 8),
                     insetT: Math.max(8, s().height - s().bottom - panelH - 4) }}>
        <Text class="text-sm text-slate-900 font-bold">{tr("この文字コードで開き直す", "Reopen with encoding")}</Text>
        <View class="flex-row gap-[6]">
          <For each={reopen}>
            {(e) => item(e.label, false, cell(reopen.length),
                         () => props.send({ type: "reopenEncoding", value: e.key }), s().canReopen)}
          </For>
        </View>
        <Text class="text-sm text-slate-900 font-bold mt-2">{tr("この文字コードで保存する", "Save with encoding")}</Text>
        <View class="flex-row gap-[6]">
          <For each={ENCODINGS}>
            {(e) => item(e.label, e.key === s().encodingKey, cell(ENCODINGS.length),
                         () => props.send({ type: "saveEncoding", value: e.key }))}
          </For>
        </View>
      </View>
    </View>
  );
}

// ---- the PDF screen: page settings on the left, the pages (drawn by the app) on the right ----------

const PDF_PANEL_W = 360;   // keep in sync with kPdfPanelW in src/app.cpp

function PdfPanel(props: { s: () => State; send: (c: Command) => void }) {
  const s = props.s;
  const st = () => s().settings;
  const set = (key: string) => (value: number | boolean | string) => props.send({ type: "setting", key, value });
  const yesNo = () => [{ label: tr("する", "On"), value: true }, { label: tr("しない", "Off"), value: false }];
  const h = () => s().height - s().top - s().bottom;
  return (
    <View class="absolute flex-col bg-white px-4 pt-3 pb-3 gap-1"
          style={{ width: PDF_PANEL_W, height: h(), insetL: 0, insetT: s().top }}>
      <View class="flex-row items-center">
        <Text class="text-lg text-slate-900 font-bold">{tr("PDF 書き出し", "Export PDF")}</Text>
        <View class="flex-1" />
        <View class="h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"
              focusable onPress={() => props.send({ type: "pdf", open: false })}>
          <Text class="text-sm text-slate-800">{tr("閉じる", "Close")}</Text>
        </View>
      </View>
      <Show when={s().pageMarkdown}>
        <Text class="text-xs text-slate-500">{tr("文書の front matter の指定が優先します", "The document's front matter comes first")}</Text>
      </Show>
      <Section title={tr("判型", "Paper")} />
      <Choice options={[{ label: "A4", value: "A4" }, { label: "A5", value: "A5" }, { label: "B5", value: "B5" },
                        { label: "B6", value: "B6" }, { label: tr("文庫", "Bunko"), value: "文庫" }, { label: tr("新書", "Shinsho"), value: "新書" }]}
              value={st().pagePaper} onPick={set("pagePaper")} />
      <Section title={tr("版面", "Layout")} />
      <Row label={tr("書字方向", "Direction")}>
        <Choice options={[{ label: tr("横書き", "Horiz."), value: false }, { label: tr("縦書き", "Vert."), value: true }]}
                value={st().pageVertical} onPick={set("pageVertical")} />
      </Row>
      <Row label={tr("文字の大きさ", "Font size")}>
        <Stepper value={st().pageFontSize} unit=" pt" decimals={1} onStep={set("pageFontSize")} />
      </Row>
      <Row label={tr("余白", "Margins")}>
        <Stepper value={st().pageMargin} zeroLabel={tr("自動", "Auto")} unit=" mm" onStep={set("pageMargin")} />
      </Row>
      <Row label={tr("段組", "Columns")}>
        <Stepper value={st().pageColumns} unit={tr(" 段", "")} onStep={set("pageColumns")} />
      </Row>
      <Row label={tr("柱（題名）", "Running head")}>
        <Choice options={yesNo()} value={st().pageHeader} onPick={set("pageHeader")} />
      </Row>
      <Row label={tr("ノンブル", "Page numbers")}>
        <Choice options={yesNo()} value={st().pageFolio} onPick={set("pageFolio")} />
      </Row>
      <Section title={tr("表示", "View")} />
      <Choice options={[{ label: tr("ページ全体", "Whole page"), value: "page" }, { label: tr("幅に合わせる", "Fit width"), value: "width" }]}
              value={s().pdfFit} onPick={(v) => props.send({ type: "pdfFit", fit: v })} />
      <View class="flex-1" />
      <Text class="text-sm text-slate-700">{s().pageCount + tr(" ページ", s().pageCount === 1 ? " page" : " pages")}</Text>
      <View class="h-[40] rounded-md items-center justify-center bg-sky-600 focus:bg-sky-500 active:bg-sky-700"
            focusable onPress={() => props.send({ type: "pdfSave" })}>
        <Text class="text-base text-white font-bold">{tr("PDF に保存…", "Save PDF…")}</Text>
      </View>
      <Text class="text-xs text-slate-500">{tr("設定はそのまま保存されます。Esc で閉じる", "Settings are kept. Esc closes")}</Text>
    </View>
  );
}

function App() {
  const [s, setS] = createSignal<State>(initial);
  const overlay = connectOverlay<State, Command>((v) => {
    const next = { ...initial, ...v };
    setLang(next.lang);
    setS(next);
  });
  const send = (c: Command) => overlay.send(c);
  return (
    <View class="flex-col" style={{ width: s().width, height: s().height }}>
      {/* top bar */}
      <View class="flex-row items-center gap-2 px-2 bg-slate-800" style={{ height: s().top }}>
        <BarButton label={tr("開く", "Open")} onPress={() => send({ type: "open" })} />
        <BarButton label={tr("保存", "Save")} onPress={() => send({ type: "save" })} />
        <BarToggle label="PDF" active={s().pdfOpen} enabled={s().hasPreview} onPress={() => send({ type: "pdf", open: !s().pdfOpen })} />
        <Show when={!s().pdfOpen && !s().helpOpen}>
          <BarButton label={tr("元に戻す", "Undo")} enabled={s().canUndo} onPress={() => send({ type: "undo" })} />
          <BarButton label={tr("やり直し", "Redo")} enabled={s().canRedo} onPress={() => send({ type: "redo" })} />
        </Show>
        <View class="flex-1 items-center justify-center overflow-hidden">
          <Text class="text-sm text-slate-100">{(s().modified ? "● " : "") + (s().title === "" ? tr("無題", "Untitled") : s().title)}</Text>
        </View>
        <Show when={!s().pdfOpen && !s().helpOpen}>
          <BarToggle label={tr("折り返し", "Wrap")} active={s().wrap} onPress={() => send({ type: "wrap" })} />
          <BarToggle label={tr("プレビュー", "Preview")} active={s().preview} enabled={s().hasPreview} onPress={() => send({ type: "preview" })} />
          <Show when={s().preview && s().canVertical}>
            <BarToggle label={tr("縦書き", "Vertical")} active={s().vertical} onPress={() => send({ type: "vertical" })} />
          </Show>
          <BarButton label={tr("検索", "Find")} onPress={() => send({ type: "find", open: !s().find.open })} />
          <BarButton label={tr("置換", "Replace")} onPress={() => send({ type: "find", open: true, replace: true })} />
        </Show>
        <BarToggle label={tr("ヘルプ", "Help")} active={s().helpOpen} onPress={() => send({ type: "help", open: !s().helpOpen })} />
        <BarButton label={tr("設定", "Settings")} onPress={() => send({ type: "settings", open: true })} />
      </View>
      {/* text area: drawn by the app */}
      <View class="flex-1" />
      {/* status bar */}
      <View class="flex-row items-center gap-4 px-3 bg-slate-200" style={{ height: s().bottom }}>
        <Text class="text-xs text-slate-700">{tr("行 ", "Ln ") + s().line + tr(", 列 ", ", Col ") + s().column}</Text>
        <Show when={s().carets > 1}>
          <Text class="text-xs text-slate-700">{s().carets + tr(" カーソル", " carets")}</Text>
        </Show>
        <Show when={s().selected > 0}>
          <Text class="text-xs text-slate-700">{s().selected + tr(" バイト選択", " bytes selected")}</Text>
        </Show>
        <View class="flex-1" />
        <Text class="text-xs text-slate-600">{s().find.error !== "" ? s().find.error : s().status}</Text>
        <View class="h-[20] px-2 rounded items-center justify-center bg-slate-300 focus:bg-slate-400 active:bg-sky-300"
              focusable onPress={() => send({ type: "mode" })}>
          <Text class="text-xs text-slate-800">{s().mode === "prose" ? tr("文章", "Prose") : s().mode === "code" ? tr("コード", "Code") : s().mode === "markdown" ? "Markdown" : s().modeLabel}</Text>
        </View>
        <Show when={s().mode === "code"}>
          <View class={s().langPickerOpen
                  ? "h-[20] px-2 rounded items-center justify-center bg-sky-600"
                  : "h-[20] px-2 rounded items-center justify-center bg-slate-300 focus:bg-slate-400 active:bg-sky-300"}
                focusable onPress={() => send({ type: "langPicker", open: !s().langPickerOpen })}>
            <Text class={s().langPickerOpen ? "text-xs text-white" : "text-xs text-slate-800"}>
              {(s().codeLanguageLabel !== "" ? s().codeLanguageLabel : tr("色なし", "Plain")) + " ▲"}</Text>
          </View>
        </Show>
        <Text class="text-xs text-slate-700">{s().newline}</Text>
        <View class={s().encPickerOpen
                ? "h-[20] px-2 rounded items-center justify-center bg-sky-600"
                : "h-[20] px-2 rounded items-center justify-center bg-slate-300 focus:bg-slate-400 active:bg-sky-300"}
              focusable onPress={() => send({ type: "encPicker", open: !s().encPickerOpen })}>
          <Text class={s().encPickerOpen ? "text-xs text-white" : "text-xs text-slate-800"}>{s().encoding + " ▲"}</Text>
        </View>
      </View>
      <Show when={s().find.open}>
        <FindBox s={s} send={send} />
      </Show>
      <Show when={s().langPickerOpen}>
        <LanguagePicker s={s} send={send} />
      </Show>
      <Show when={s().encPickerOpen}>
        <EncodingPicker s={s} send={send} />
      </Show>
      <Show when={s().pdfOpen}>
        <PdfPanel s={s} send={send} />
      </Show>
      <Show when={s().settingsOpen}>
        <SettingsDialog s={s} send={send} />
      </Show>
    </View>
  );
}

mount(() => <App />);
