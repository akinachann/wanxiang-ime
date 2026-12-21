(function () {
  "use strict";
  const own = (v, k) => Object.prototype.hasOwnProperty.call(v, k);
  const object = (v) => v !== null && typeof v === "object" && !Array.isArray(v);
  const get = (v, k) => object(v) && own(v, k) ? v[k] : undefined;
  const primitive = (v) => v === null || ["string", "number", "boolean"].includes(typeof v);
  const string = (v, k) => typeof get(v, k) === "string" ? v[k] : undefined;
  const clone = (v) => JSON.parse(JSON.stringify(v));
  const fail = (message) => { throw new Error(message); };
  const appIds = new Set(["undo","redo","cursor_move","floating_toggle","split_keyboard","clipboard","more","theme_toggle","random_theme","language_switch","theme","icon_theme","input_method_options","switch_input_method","rime_schema_menu","reload_config","virtual_keyboard","one_handed_keyboard","browse_user_data_dir","settings_global_options","settings_input_methods","settings_candidates_window","settings_clipboard","settings_symbol","settings_input_stats","settings_js_plugins","settings_scheme_updates","settings_data_backup","settings_advanced","settings_developer","settings_about","settings_license","edit_text_keyboard_layout","text_keyboard_layout_file_select","text_keyboard_layout_profiles","edit_fontset","ai_assistant","js_tools","text_processing"]);
  const popupAppIds = new Set(["addon_list", "edit_buttons", "split_keyboard_calibration", "web_editor_bridge"]);
  const editIds = new Set(["copy", "cut", "paste", "selectAll", "undo", "redo"]);
  const validId = (id) => typeof id === "string" && /^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$/.test(id);
  const jsCommand = (id) => typeof id === "string" && id.startsWith("js.") && validId(id.slice(3));
  function serviceBinding(id) {
    if (!id.startsWith("service.")) return false;
    const parts = id.slice(8).split("/");
    if (parts.length !== 3 || parts.some((part) => !part)) return false;
    try {
      const [plugin, service, mode] = parts.map((part) => decodeURIComponent(part.replace(/\+/g, " ")));
      if (!plugin.startsWith("js:") || !validId(plugin.slice(3)) || !service.trim() || !/^[a-z0-9][a-z0-9._-]{0,63}$/.test(mode)) return false;
      const encode = (part) => encodeURIComponent(part).replace(/[!'()*]/g, (c) => "%" + c.charCodeAt(0).toString(16).toUpperCase());
      return id === "service." + [plugin, service, mode].map(encode).join("/");
    } catch (_) { return false; }
  }
  function buttonAction(id) {
    if (typeof id !== "string") return false;
    if (appIds.has(id) || id === "voice_input" || serviceBinding(id)) return true;
    if (!id.startsWith("js_app:js:")) return false;
    const parts = id.slice(10).split("/");
    return parts.length === 2 && parts.every(validId);
  }
  function definition(document, profile, kind, name) {
    let found;
    for (const library of [get(document, "definitions"), get(profile, "definitions"), profile]) {
      const group = get(library, kind);
      if (object(group) && own(group, name)) found = group[name];
    }
    return found;
  }
  function appCommand(step) {
    const id = string(step, "id");
    if (id?.trim()) return { type: "app", code: id };
    const command = string(step, "command");
    if (command === "select_all") return { type: "edit", code: "selectAll" };
    if (["copy", "cut", "paste"].includes(command)) return { type: "edit", code: command };
    if (command === "expand_toolbar" || command === "toggle_toolbar_container") {
      const container = string(step, "container") ?? string(get(step, "args"), "container");
      if (command === "expand_toolbar" && !own(step, "container") && !own(step, "args")) return { type: "app", code: "more" };
      if (!container?.trim()) fail("工具栏命令需要非空 container");
      return { type: "app", code: "toolbar_folder:" + container };
    }
    if (!buttonAction(command) && !jsCommand(command)) fail("应用动作需要 id 或有效 command");
    return { type: "app", code: command };
  }
  function validateKey(key, where) {
    if (!object(key)) fail(where + " 必须是按键对象");
    // LayoutJsonUtils accepts primitive key names, including the Android name fallback.
    if (own(key, "fcitx")) { if (primitive(key.fcitx)) return; fail(where + " 的 fcitx 必须是原始值"); }
    if (own(key, "android") && primitive(key.android)) return;
    fail(where + " 缺少 fcitx 或 android 键码");
  }
  function validateStep(value, document, profile, where) {
    // References resolve once; action definitions cannot recursively name an action or macro.
    const step = primitive(value) ? definition(document, profile, "actions", String(value)) : value;
    if (!object(step)) fail(where + " 引用了不存在的动作或不是动作对象");
    if (["tap", "down", "up"].includes(step.type)) {
      if (!Array.isArray(step.keys) || !step.keys.length) fail(where + " 至少需要一个按键");
      step.keys.forEach((key, i) => validateKey(key, where + ".keys[" + i + "]"));
    } else if (step.type === "text") {
      if (typeof step.text !== "string" || !step.text.length) fail(where + " 文本不能为空");
    } else if (step.type === "edit") {
      const action = own(step, "action") ? step.action : "copy";
      if (!editIds.has(action) || (!own(step, "action") && !own(step, "command"))) fail(where + " 编辑动作无效");
    } else if (step.type === "app") {
      const action = appCommand(step);
      if (action.type === "edit") return;
      if (!buttonAction(action.code) && !jsCommand(action.code) && !popupAppIds.has(action.code) &&
          !(action.code.startsWith("toolbar_folder:") && action.code.slice(15).trim())) fail(where + " 应用动作无效：" + action.code);
    } else if (step.type === "shortcut") {
      const modifiers = own(step, "modifiers") ? step.modifiers : own(step, "modifier") ? [step.modifier] : [];
      if (!Array.isArray(modifiers) || !modifiers.length) fail(where + " 快捷键需要修饰键");
      modifiers.forEach((key) => validateKey(key, where));
      validateKey(step.key, where);
    } else if (step.type === "layer") {
      if (typeof step.mode !== "string" || !["to", "back", "osl"].includes(step.mode.toLowerCase()) ||
          (step.mode.toLowerCase() !== "back" && typeof step.target !== "string") ||
          (own(step, "target") && !primitive(step.target))) fail(where + " 层动作无效");
    } else fail(where + " 不支持的动作类型：" + step.type);
  }
  function validateCandidate(value, document, profile, where) {
    if (typeof value === "string") { if (!value.length) fail(where + " 不能是空字符串"); return; }
    if (!object(value)) fail(where + " 必须是非空字符串或候选对象");
    let item = value;
    if (typeof value.ref === "string") {
      const key = definition(document, profile, "keys", value.ref);
      if (!object(key)) fail(where + " 引用了不存在的按键定义");
      const tap = own(key, "tap") ? key.tap : key;
      item = { ...(own(key, "label") ? { label: key.label } : {}), ...(own(key, "icon") ? { icon: key.icon } : {}),
        ...(object(tap) ? tap : { action: tap }), ...Object.fromEntries(Object.entries(value).filter(([k]) => k !== "ref")) };
    }
    if (typeof item.icon === "string") {
      const resource = definition(document, profile, "icons", item.icon);
      const icon = resource !== undefined && primitive(resource) ? String(resource) : item.icon;
      if (!new RegExp("^(?:[a-zA-Z0-9_.-]+|file:button_icons/[a-zA-Z0-9_-]+[.][a-zA-Z0-9]+)$").test(icon)) fail(where + " 图标引用无效");
    }
    if (item.type === "text" || (own(item, "text") && !own(item, "type"))) {
      if (typeof item.text !== "string" || !item.text.length) fail(where + " 文本不能为空");
      return;
    }
    const steps = own(item, "macro") ? (primitive(item.macro) ? definition(document, profile, "macros", String(item.macro)) : item.macro)
      : own(item, "actions") ? item.actions : own(item, "action") && item.type !== "edit" ? [item.action] : [item];
    if (!Array.isArray(steps) || !steps.length) fail(where + " 需要非空宏或有效动作");
    steps.forEach((step, i) => validateStep(step, document, profile, where + "[" + i + "]"));
  }
  function selectedProfile(document) { return object(get(document, "profiles")) ? document.selected : "default"; }
  function profileNames(document) { return object(get(document, "profiles")) ? Object.keys(document.profiles) : ["default"]; }
  function getProfile(document, name = selectedProfile(document)) {
    return object(get(document, "profiles")) ? get(document.profiles, name) : name === "default" ? document : undefined;
  }
  function schemaNames(document, name = selectedProfile(document)) {
    const profile = getProfile(document, name);
    return object(get(profile, "schemas")) ? Object.keys(profile.schemas) : object(profile) ? ["default"] : [];
  }
  function getTable(document, schema = "default", name = selectedProfile(document)) {
    const profile = getProfile(document, name);
    return object(get(profile, "schemas")) ? get(profile.schemas, schema) : schema === "default" ? profile : undefined;
  }
  function normalize(document) {
    if (!object(document)) fail("弹出字符配置必须是 JSON 对象");
    const copy = clone(document);
    if (object(copy.profiles) && (typeof copy.selected !== "string" || !copy.selected.trim() || !own(copy.profiles, copy.selected))) fail("selected 必须指向已有配置");
    for (const name of profileNames(copy)) {
      const profile = getProfile(copy, name);
      if (!name.trim() || !object(profile) || object(get(profile, "profiles"))) fail("配置名称或结构无效");
      for (const schema of schemaNames(copy, name)) {
        const table = getTable(copy, schema, name);
        if (!schema.trim() || !object(table)) fail("方案名称或映射表无效");
        for (const [key, item] of Object.entries(table)) {
          if (!key.trim()) fail("映射键名不能为空");
          const arrays = object(item) ? ["normal", "shifted"].filter((state) => own(item, state)).map((state) => item[state]).filter((v) => v !== null) : [item];
          if (object(item) && !own(item, "normal") && !own(item, "shifted")) fail(key + " 至少需要 normal 或 shifted");
          for (const values of arrays) {
            if (!Array.isArray(values)) fail(key + " 的候选必须是数组，状态可显式为 null");
            values.forEach((v, i) => validateCandidate(v, copy, profile, name + "." + schema + "." + key + "[" + i + "]"));
          }
        }
      }
    }
    return copy;
  }
  function entries(document, schema = "default", shifted = false, name = selectedProfile(document)) {
    const state = shifted ? "shifted" : "normal";
    return Object.fromEntries(Object.entries(getTable(document, schema, name) || {}).flatMap(([key, item]) => {
      const value = object(item) ? get(item, state) : shifted ? undefined : item;
      return value === undefined ? [] : [[key, value === null ? [] : clone(value)]];
    }));
  }
  function resolve(document, key, schema = "default", shifted = false, literal = key, name = selectedProfile(document)) {
    const lookup = (schemaName, shift) => {
      const table = getTable(document, schemaName, name);
      if (!object(table)) return undefined;
      const item = get(table, key);
      const value = shift ? (object(item) && own(item, "shifted") ? item.shifted : literal !== key ? get(table, literal) : undefined)
        : object(item) ? get(item, "normal") : item;
      return value === null ? [] : Array.isArray(value) ? clone(value) : undefined;
    };
    return lookup(schema, shifted) ?? lookup("default", shifted) ?? (shifted ? lookup(schema, false) ?? lookup("default", false) : undefined);
  }
  function updateProfile(document, name, update) {
    const copy = clone(document);
    if (object(copy.profiles)) { if (!own(copy.profiles, name)) fail("配置不存在"); copy.profiles[name] = update(copy.profiles[name]); return copy; }
    if (name !== "default") fail("配置不存在");
    return update(copy);
  }
  function replaceTable(document, schema, table, name) {
    return updateProfile(document, name, (profile) => object(profile.schemas)
      ? { ...profile, schemas: { ...profile.schemas, [schema]: table } }
      : schema === "default" ? table : { schemas: { default: profile, [schema]: table } });
  }
  function replaceEntries(document, schema, shifted, visible, name = selectedProfile(document)) {
    if (!object(visible) || Object.values(visible).some((values) => !Array.isArray(values))) fail("候选映射必须是数组表");
    const previous = getTable(document, schema, name);
    const table = clone(previous || {});
    const state = shifted ? "shifted" : "normal";
    for (const key of new Set([...Object.keys(table), ...Object.keys(visible)])) {
      const old = get(table, key);
      const states = object(old) ? { ...old } : old === undefined ? {} : { normal: old };
      if (!own(visible, key)) delete states[state];
      // The editor displays null as []; an unchanged empty list must retain explicit null.
      else if (states[state] !== null || visible[key].length) states[state] = clone(visible[key]);
      if (!Object.keys(states).length) delete table[key];
      else Object.defineProperty(table, key, { value: !object(old) && Object.keys(states).length === 1 && own(states, "normal") ? states.normal : states, enumerable: true, writable: true, configurable: true });
    }
    if (!previous && !Object.keys(table).length) return clone(document);
    return replaceTable(document, schema, table, name);
  }
  function renameKey(document, schema, oldKey, newKey, name = selectedProfile(document)) {
    const table = getTable(document, schema, name);
    if (typeof newKey !== "string" || !newKey.trim() || !object(table) || !own(table, oldKey) || (oldKey !== newKey && own(table, newKey))) fail("键名为空、重复或映射不存在");
    return replaceTable(document, schema, Object.fromEntries(Object.entries(table).map(([k, v]) => [k === oldKey ? newKey : k, clone(v)])), name);
  }
  function removeKey(document, schema, key, name = selectedProfile(document)) {
    const source = getTable(document, schema, name);
    if (!object(source) || !own(source, key)) return clone(document);
    const table = clone(source); delete table[key];
    return replaceTable(document, schema, table, name);
  }
  function addProfile(document, name) {
    const id = typeof name === "string" ? name.trim() : ""; if (!id || profileNames(document).includes(id)) fail("配置名不能为空或重复");
    // A legacy root becomes the default profile; it must not also remain at the new root.
    const copy = object(document.profiles) ? clone(document) : { selected: "default", profiles: { default: clone(document) } };
    Object.defineProperty(copy.profiles, id, { value: { schemas: { default: {} } }, enumerable: true, configurable: true, writable: true });
    copy.selected = id; return copy;
  }
  function removeProfile(document, name = selectedProfile(document)) {
    if (!object(document.profiles) && name === "default") return clone(document);
    if (!object(document.profiles) || !own(document.profiles, name)) fail("配置不存在");
    if (Object.keys(document.profiles).length <= 1) fail("至少保留一个配置");
    const copy = clone(document); delete copy.profiles[name];
    if (copy.selected === name) copy.selected = own(copy.profiles, "default") ? "default" : Object.keys(copy.profiles)[0];
    return copy;
  }
  function selectProfile(document, name) {
    if (!object(document.profiles)) { if (name === "default") return clone(document); fail("配置不存在"); }
    if (!own(document.profiles, name)) fail("配置不存在");
    return { ...clone(document), selected: name };
  }
  function addSchema(document, name, profileName = selectedProfile(document)) {
    const id = typeof name === "string" ? name.trim() : ""; if (!id || schemaNames(document, profileName).includes(id)) fail("方案名不能为空或重复");
    return updateProfile(document, profileName, (profile) => object(profile.schemas)
      ? { ...profile, schemas: { ...profile.schemas, [id]: {} } } : { schemas: { default: profile, [id]: {} } });
  }
  function removeSchema(document, schema, name = selectedProfile(document)) {
    const names = schemaNames(document, name);
    if (!names.includes(schema)) fail("方案不存在");
    if (names.length <= 1) fail("至少保留一个方案");
    return updateProfile(document, name, (profile) => { const schemas = { ...profile.schemas }; delete schemas[schema]; return { ...profile, schemas }; });
  }
  function keyNames(document, name = selectedProfile(document)) {
    return [...new Set(schemaNames(document, name).flatMap((schema) => Object.keys(getTable(document, schema, name) || {})))].sort();
  }
  window.F5aPopupProfiles = { normalize, appCommand, profileNames, selectedProfile, getProfile, schemaNames, getTable,
    entries, resolve, replaceEntries, renameKey, removeKey, addProfile, removeProfile, selectProfile, addSchema, removeSchema, keyNames };
})();
