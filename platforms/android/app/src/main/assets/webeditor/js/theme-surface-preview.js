/* ThemeSurface / ThemeSurfaceImage / KeyView preview rules.
 * Source contract: 万象拼音 b65bdfcd, data/theme and input/keyboard/KeyView.
 * Browser-only painting is deliberately separate from pure selection/patch geometry.
 */
(function (root) {
  "use strict";
  const own = (object, name) => Object.prototype.hasOwnProperty.call(object || {}, name) ? object[name] : undefined;
  const finite = (value, fallback) => Number.isFinite(Number(value)) ? Number(value) : fallback;
  const positive = (value, fallback = 1) => Math.max(0.001, finite(value, fallback));
  const live = new WeakMap();
  const imageCache = new Map();
  const MAX_DIMENSION = 2048;
  const MAX_BYTES = 16 * 1024 * 1024;

  function descriptor(ref, slot, source, preserveArt, useNinePatch = true) {
    return typeof ref === "string" && ref.trim() ? { ref, slot, source, preserveArt: !!preserveArt, useNinePatch } : null;
  }
  function surface(fields, slot, source = "slot", useNinePatch = true) {
    return descriptor(own(fields.surfaceImages, slot), slot, source,
      slot === "BAR" || slot === "SPACE" || slot === "SPACE_PRESSED", useNinePatch);
  }
  const compact = values => values.filter(Boolean);

  /** keyAddress is the native group/row/sourceIndex address, all indices one based. */
  function resolveKeySpec(themeFields = {}, key = {}) {
    const fields = themeFields || {};
    const type = String(key.type || "");
    const viewId = String(key.viewId || "").replace(/^.*[./]/, "");
    const isSpace = type === "SpaceKey" || viewId === "button_space";
    const isBackspace = type === "BackspaceKey" || viewId === "button_backspace";
    const isReturn = type === "ReturnKey" || viewId === "button_return";
    const isLayout = type === "LayoutSwitchKey" || viewId === "button_layout_switch";
    const alternativeDefaults = ["CapsKey", "BackspaceKey", "LayoutSwitchKey", "MiniSpaceKey", "StickyModifierKey"];
    const variant = String(key.variant || (alternativeDefaults.includes(type) ? "alternative" : "normal")).toLowerCase();
    const slot = isReturn || variant === "accent" ? "ACTION" : isSpace || isLayout || variant === "alternative" ? "FUNCTION" : "LETTER";
    const images = own(fields.keySurfaceImages, key.keyAddress) || {};
    const disabled = !!(key.transparentBackground || key.stickyActive || key.isStickyActiveAppearance);
    const special = isSpace ? "SPACE" : isBackspace ? "BACKSPACE" : null;
    return {
      kind: "key", baseSlot: slot, isSpace, disabled, joinLeft: images.joinLeft === true, joinRight: images.joinRight === true,
      normal: disabled ? [] : compact([
        descriptor(images.normal, null, "key", images.preserveArt),
        special && surface(fields, special, "special"), surface(fields, slot), surface(fields, "KEY", "generic")
      ]),
      pressed: disabled ? [] : compact([
        descriptor(images.pressed, null, "key", images.preserveArt),
        special && surface(fields, special + "_PRESSED", "special"),
        surface(fields, slot + "_PRESSED"), surface(fields, "KEY_PRESSED", "generic")
      ]),
      selected: [],
      decoration: disabled || !isSpace ? [] : compact([surface(fields, "SPACE_DECORATION", "decoration")])
    };
  }

  /** BAR's capsule/color fallback and nullable colors remain the caller's responsibility. */
  function resolveSurfaceSpec(themeFields = {}, role, options = {}) {
    const fields = themeFields || {};
    const slot = String(role || "").toUpperCase();
    if (slot === "FLOATING_CANDIDATE") {
      return { kind: "floating_candidate", normal: fields.floatingCandidatesUseNinePatch === false ? [] :
        compact(["PREEDIT", "CANDIDATE", "TOOL", "FUNCTION"].map(name => surface(fields, name))).map(item => ({ ...item, requireNinePatch: true })),
      pressed: [], selected: [], decoration: [], joinLeft: false, joinRight: false };
    }
    const usesBarPatch = slot === "CANDIDATE" || (slot === "TOOL" && options.barStyle !== false);
    const useNinePatch = options.useNinePatch !== undefined ? options.useNinePatch !== false : !usesBarPatch || fields.candidateBarUsesNinePatch !== false;
    const normal = slot === "BAR" && fields.barUsesSurfaceImage === false ? [] : compact([surface(fields, slot, "slot", useNinePatch)]);
    return {
      kind: slot.toLowerCase(), selectedState: !!options.selected, normal,
      pressed: ["TOOL", "CANDIDATE", "KEY", "LETTER", "FUNCTION", "ACTION", "BACKSPACE", "SPACE"].includes(slot)
        ? compact([surface(fields, slot + "_PRESSED", "slot", useNinePatch)]) : [],
      selected: ["CANDIDATE", "SYMBOL"].includes(slot) ? compact([surface(fields, slot + "_HIGHLIGHT", "slot", useNinePatch)]) : [],
      decoration: [], joinLeft: false, joinRight: false
    };
  }

  /** Availability must describe successful decoding, not merely a path's existence. */
  function selectImages(spec, available = () => true) {
    const first = list => (list || []).find(item => available(item.ref, item)) || null;
    const normal = first(spec.normal);
    let pressed = spec.pressed || [];
    if (spec.kind === "key" && normal) {
      if (normal.source === "key") pressed = pressed.filter(item => item.source === "key");
      else if (spec.isSpace && normal.source === "special") pressed = pressed.filter(item => item.source === "key" || item.source === "special");
    }
    return { normal, pressed: first(pressed), selected: first(spec.selected),
      decoration: spec.kind === "key" && normal && (normal.source === "key" || normal.source === "special") ? null : first(spec.decoration) };
  }

  function requireValue(condition, message) { if (!condition) throw new Error(message); }
  function validatePixels(width, height, data) {
    requireValue(Number.isInteger(width) && Number.isInteger(height) && width > 0 && height > 0 && width <= MAX_DIMENSION && height <= MAX_DIMENSION, "Invalid theme PNG dimensions");
    requireValue(data && data.length === width * height * 4, "Invalid RGBA pixel buffer");
  }
  function samePixel(a, b) { return a.every((value, index) => value === b[index]); }
  function segmentCount(divisions, size) {
    return divisions.length + 1 - (divisions[0] === 0 ? 1 : 0) - (divisions[divisions.length - 1] === size ? 1 : 0);
  }
  function contentInsets(width, height, pixel, declared) {
    const cx = Math.floor(width / 2), cy = Math.floor(height / 2);
    const alpha = pixel(cx, cy)[3], threshold = Math.max(1, Math.floor(alpha * 7 / 8));
    function edge(size, sample) {
      if (!alpha) return 0;
      for (let i = 0; i < size; i++) if (sample(i) >= threshold) return i;
      return 0;
    }
    const visible = { left: edge(cx, i => pixel(i, cy)[3]), right: edge(width - cx, i => pixel(width - 1 - i, cy)[3]),
      top: edge(cy, i => pixel(cx, i)[3]), bottom: edge(height - cy, i => pixel(cx, height - 1 - i)[3]) };
    function merge(size, start, end, visibleStart, visibleEnd) {
      if (!(start >= 0 && start < size && end >= 0 && end < size && start + end < size)) return [visibleStart, visibleEnd];
      const a = Math.max(start, visibleStart), b = Math.max(end, visibleEnd);
      return a + b < size ? [a, b] : [start, end];
    }
    const [left, right] = merge(width, declared.left, declared.right, visible.left, visible.right);
    const [top, bottom] = merge(height, declared.top, declared.bottom, visible.top, visible.bottom);
    return { content: { left, top, right, bottom }, visible };
  }

  /** Parse the Android source .9.png marker border without changing the source RGBA array. */
  function parseNinePatch(width, height, data) {
    validatePixels(width, height, data);
    const w = width - 2, h = height - 2;
    requireValue(w > 0 && h > 0, "Nine-patch needs a one-pixel marker border");
    const pixel = (x, y) => Array.from(data.subarray ? data.subarray((y * width + x) * 4, (y * width + x) * 4 + 4) : data.slice((y * width + x) * 4, (y * width + x) * 4 + 4));
    const corner = pixel(0, 0);
    const blank = p => samePixel(p, corner) || (p[3] === 0 && corner[3] === 0);
    requireValue(corner[3] === 0 || samePixel(corner, [255, 255, 255, 255]), "Invalid nine-patch border");
    [[width - 1, 0], [0, height - 1], [width - 1, height - 1]].forEach(([x, y]) => requireValue(blank(pixel(x, y)), "Invalid nine-patch corner"));
    function markers(size, sample, optical = false) {
      const divisions = [];
      let previous = false;
      for (let index = 0; index < size; index++) {
        const p = sample(index), marked = samePixel(p, [0, 0, 0, 255]);
        requireValue(marked || blank(p) || (optical && samePixel(p, [255, 0, 0, 255])), "Invalid nine-patch marker");
        if (marked !== previous) divisions.push(index);
        previous = marked;
      }
      if (previous) divisions.push(size);
      return divisions;
    }
    const xDivs = markers(w, i => pixel(i + 1, 0));
    const yDivs = markers(h, i => pixel(0, i + 1));
    requireValue(xDivs.length && yDivs.length, "Nine-patch is missing stretch markers");
    const cx = markers(w, i => pixel(i + 1, height - 1), true);
    const cy = markers(h, i => pixel(width - 1, i + 1), true);
    requireValue(cx.length <= 2 && cy.length <= 2, "Invalid nine-patch content markers");
    requireValue(xDivs.length <= 254 && yDivs.length <= 254 && segmentCount(xDivs, w) * segmentCount(yDivs, h) <= 255, "Nine-patch has too many regions");
    const declared = { left: cx[0] || 0, right: cx.length ? w - cx[cx.length - 1] : 0, top: cy[0] || 0, bottom: cy.length ? h - cy[cy.length - 1] : 0 };
    return { width: w, height: h, x: 1, y: 1, xDivs, yDivs, declared,
      ...contentInsets(w, h, (x, y) => pixel(x + 1, y + 1), declared) };
  }

  /** npTc in a PNG uses network-endian divisions/padding; browser decoding retains cropped pixels. */
  function parsePngNinePatch(input) {
    const bytes = input instanceof Uint8Array ? input : new Uint8Array(input);
    requireValue(bytes.length >= 24 && bytes.length <= MAX_BYTES, "Invalid PNG size");
    [137, 80, 78, 71, 13, 10, 26, 10].forEach((value, index) => requireValue(bytes[index] === value, "Expected a PNG"));
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const nameAt = offset => String.fromCharCode(...bytes.subarray(offset, offset + 4));
    requireValue(nameAt(12) === "IHDR", "Expected PNG dimensions");
    const width = view.getUint32(16), height = view.getUint32(20);
    requireValue(width > 0 && height > 0 && width <= MAX_DIMENSION && height <= MAX_DIMENSION, "Invalid theme PNG dimensions");
    for (let offset = 8; offset + 12 <= bytes.length;) {
      const length = view.getUint32(offset), end = offset + 12 + length;
      requireValue(end <= bytes.length, "Truncated PNG chunk");
      const name = nameAt(offset + 4);
      if (name === "npTc") {
        const start = offset + 8, nx = bytes[start + 1], ny = bytes[start + 2], colors = bytes[start + 3];
        requireValue(length >= 32 && nx >= 2 && ny >= 2 && nx % 2 === 0 && ny % 2 === 0 && length === 32 + 4 * (nx + ny + colors), "Invalid compiled nine-patch");
        const xDivs = Array.from({ length: nx }, (_, i) => view.getInt32(start + 32 + i * 4));
        const yDivs = Array.from({ length: ny }, (_, i) => view.getInt32(start + 32 + (nx + i) * 4));
        const valid = (list, size) => list[0] >= 0 && list[list.length - 1] <= size && list.every((v, i) => !i || list[i - 1] < v);
        requireValue(valid(xDivs, width) && valid(yDivs, height) && colors === segmentCount(xDivs, width) * segmentCount(yDivs, height), "Invalid compiled nine-patch");
        const declared = { left: view.getInt32(start + 12), right: view.getInt32(start + 16), top: view.getInt32(start + 20), bottom: view.getInt32(start + 24) };
        return { width, height, x: 0, y: 0, xDivs, yDivs, declared, content: { ...declared }, visible: { left: 0, right: 0, top: 0, bottom: 0 } };
      }
      if (name === "IEND") break;
      offset = end;
    }
    return null;
  }

  /** Fixed segments shrink only when the destination is narrower than all fixed segments. */
  function axisSegments(size, divisions, target) {
    target = Math.max(0, finite(target, 0));
    const stretch = divisions.reduce((sum, value, i) => sum + (i % 2 ? value - divisions[i - 1] : 0), 0);
    const fixed = size - stretch;
    const fixedScale = target < fixed ? target / fixed : 1;
    const stretchScale = stretch ? Math.max(0, target - fixed) / stretch : 0;
    const result = [];
    let from = 0, to = 0;
    divisions.concat(size).forEach((end, index) => {
      const length = end - from, destinationLength = length * (index % 2 ? stretchScale : fixedScale);
      if (length > 0) result.push({ source: from, sourceLength: length, destination: to, destinationLength, stretch: index % 2 === 1 });
      from = end;
      to += destinationLength;
    });
    return result;
  }
  function axisPadding(size, divisions, target, leading, trailing) {
    const stretchBefore = edge => divisions.reduce((sum, value, i) => sum + (i % 2 ? Math.max(0, Math.min(edge, value) - divisions[i - 1]) : 0), 0);
    const stretch = stretchBefore(size), fixed = size - stretch;
    const leadingStretch = stretchBefore(leading), trailingStretch = stretch - stretchBefore(size - trailing);
    const fixedScale = target < fixed ? target / fixed : 1, stretchScale = Math.max(0, target - fixed) / stretch;
    return [Math.ceil((leading - leadingStretch) * fixedScale + leadingStretch * stretchScale),
      Math.ceil((trailing - trailingStretch) * fixedScale + trailingStretch * stretchScale)];
  }
  function patchFrame(patch, width, height, options = {}) {
    if (options.preserveArt) {
      const scale = Math.min(width / patch.width, height / patch.height);
      return { width: Math.max(1, Math.round(width / scale)), height: patch.height, sx: width / Math.max(1, Math.round(width / scale)), sy: scale, y: (height - patch.height * scale) / 2 };
    }
    const scale = positive(options.patchScale);
    const w = Math.max(1, Math.round(width / scale)), h = Math.max(1, Math.round(height / scale));
    return { width: w, height: h, sx: width / w, sy: height / h, y: 0 };
  }
  function patchPadding(patch, width, height, options = {}) {
    if (!patch || width <= 0 || height <= 0) return null;
    const frame = patchFrame(patch, width, height, options), edges = options.visible ? patch.visible : patch.content;
    const [left, right] = axisPadding(patch.width, patch.xDivs, frame.width, edges.left, edges.right);
    const [top, bottom] = axisPadding(patch.height, patch.yDivs, frame.height, edges.top, edges.bottom);
    return { left: Math.ceil(left * frame.sx), right: Math.ceil(right * frame.sx),
      top: Math.ceil(frame.y + top * frame.sy), bottom: Math.ceil(frame.y + bottom * frame.sy) };
  }
  function drawPatch(context, image, patch, x, y, width, height, options = {}) {
    const frame = patchFrame(patch, width, height, options);
    const xs = axisSegments(patch.width, patch.xDivs, frame.width), ys = axisSegments(patch.height, patch.yDivs, frame.height);
    for (const xp of xs) for (const yp of ys) {
      if (xp.destinationLength <= 0 || yp.destinationLength <= 0) continue;
      context.drawImage(image, patch.x + xp.source, patch.y + yp.source, xp.sourceLength, yp.sourceLength,
        x + xp.destination * frame.sx, y + frame.y + yp.destination * frame.sy, xp.destinationLength * frame.sx, yp.destinationLength * frame.sy);
    }
  }
  function faceInsets(spec, value = {}) {
    const horizontal = Math.max(0, finite(value.horizontal, 0)), vertical = Math.max(0, finite(value.vertical, 0));
    return { left: spec.joinLeft ? 0 : Math.max(0, finite(value.left, horizontal)), right: spec.joinRight ? 0 : Math.max(0, finite(value.right, horizontal)),
      top: Math.max(0, finite(value.top, vertical)), bottom: Math.max(0, finite(value.bottom, vertical)) };
  }
  function canvasFor(document, options, width, height) {
    const canvas = options.createCanvas ? options.createCanvas(width, height) : document.createElement("canvas");
    canvas.width = width; canvas.height = height;
    return canvas;
  }
  async function bytesFor(asset) {
    if (asset.bytes) return asset.bytes instanceof Uint8Array ? asset.bytes : new Uint8Array(asset.bytes);
    if (asset.blob && typeof asset.blob.arrayBuffer === "function") return new Uint8Array(await asset.blob.arrayBuffer());
    if (typeof root.fetch !== "function") return null;
    try {
      const response = await root.fetch(asset.url);
      if (!response.ok) return null;
      const length = Number(response.headers?.get("content-length"));
      if (length > MAX_BYTES) throw new Error("Invalid PNG size");
      return new Uint8Array(await response.arrayBuffer());
    } catch (error) {
      if (error.message === "Invalid PNG size") throw error;
      return null;
    }
  }
  function browserImage(url) {
    return new Promise((resolve, reject) => {
      const image = new root.Image();
      image.onload = () => resolve(image);
      image.onerror = () => reject(new Error("Cannot decode theme PNG"));
      image.src = url;
    });
  }
  async function loadAsset(ref, options, document) {
    const resolved = await options.resolveAsset(ref);
    if (!resolved) return null;
    const asset = typeof resolved === "string" ? { url: resolved } : resolved;
    if (typeof asset.url !== "string" || !asset.url) return null;
    const filename = asset.filename || asset.path || ref;
    // Custom test/host loaders have their own lifetime; only share the browser decoder cache.
    const cacheKey = asset.url + "\n" + filename;
    const cache = options.loadImage ? null : imageCache;
    if (cache?.has(cacheKey)) return cache.get(cacheKey);
    const pending = (async () => {
      const [image, bytes] = await Promise.all([(options.loadImage || browserImage)(asset.url, asset), bytesFor(asset)]);
      const width = image.naturalWidth || image.width, height = image.naturalHeight || image.height;
      requireValue(Number.isInteger(width) && width > 0 && width <= MAX_DIMENSION && Number.isInteger(height) && height > 0 && height <= MAX_DIMENSION, "Invalid theme PNG dimensions");
      let patch = bytes ? parsePngNinePatch(bytes) : null;
      const isSourcePatch = !patch && /\.9\.png(?:[?#].*)?$/i.test(filename);
      if (patch || isSourcePatch) {
        const source = canvasFor(document, options, width, height), context = source.getContext("2d", { willReadFrequently: true });
        requireValue(context, "Canvas is unavailable");
        context.drawImage(image, 0, 0);
        const pixels = context.getImageData(0, 0, width, height).data;
        if (isSourcePatch) patch = parseNinePatch(width, height, pixels);
        else {
          requireValue(patch.width === width && patch.height === height, "Compiled nine-patch dimensions differ");
          const sample = (x, y) => pixels.subarray((y * width + x) * 4, (y * width + x) * 4 + 4);
          Object.assign(patch, contentInsets(width, height, sample, patch.declared));
        }
      }
      return { image, width, height, patch };
    })().catch(() => null);
    if (cache) {
      cache.set(cacheKey, pending);
      if (cache.size > 64) cache.delete(cache.keys().next().value);
    }
    return pending;
  }
  function drawImage(context, decoded, spec, box, options) {
    const { image, patch } = decoded;
    if (patch && spec.source !== "decoration") {
      drawPatch(context, image, patch, box.x, box.y, box.width, box.height, { preserveArt: spec.preserveArt, patchScale: options.patchScale });
      return;
    }
    const sourceWidth = patch ? patch.width : decoded.width, sourceHeight = patch ? patch.height : decoded.height;
    let { x, y, width, height } = box;
    if (spec.preserveArt || spec.source === "decoration") {
      const scale = Math.min(width / sourceWidth, height / sourceHeight), w = sourceWidth * scale, h = sourceHeight * scale;
      x += spec.source === "decoration" ? width - w : (width - w) / 2;
      y += spec.source === "decoration" ? height - h : (height - h) / 2;
      width = w; height = h;
    }
    context.drawImage(image, patch ? patch.x : 0, patch ? patch.y : 0, sourceWidth, sourceHeight, x, y, width, height);
  }

  async function loadSelection(spec, options, document) {
    const images = new Map();
    const refs = [...new Set([...(spec.normal || []), ...(spec.pressed || []), ...(spec.selected || []), ...(spec.decoration || [])].map(item => item.ref))];
    await Promise.all(refs.map(async ref => {
      try { images.set(ref, await loadAsset(ref, options, document)); } catch (_) { images.set(ref, null); }
    }));
    const selection = selectImages(spec, (ref, item) => {
      const image = images.get(ref);
      return !!image && (!item.requireNinePatch || !!image.patch) && (item.useNinePatch || !image.patch || item.source === "decoration");
    });
    return { images, selection };
  }
  function selectedImage(spec, selection, pressed, selected) {
    if (pressed && selection.pressed) return selection.pressed;
    // Selected candidates/symbols without selected art keep the caller's selected fill.
    if (selected && (spec.kind === "candidate" || spec.kind === "symbol")) return selection.selected;
    return selection.normal;
  }
  // KeyView merges normal/pressed padding so changing state never moves the hint anchors.
  // These are host-relative insets; the caller adds the native 1 dp label clearance.
  function labelPaddingFor(images, selection, spec, width, height, options, visible = false) {
    const insets = faceInsets(spec, options.insets);
    const values = [selection.normal, selection.pressed].filter(Boolean).map(item => {
      const patch = images.get(item.ref)?.patch;
      return patchPadding(patch, width - insets.left - insets.right, height - insets.top - insets.bottom,
        { visible, preserveArt: item.preserveArt, patchScale: options.patchScale });
    }).filter(Boolean);
    return values.length ? Object.fromEntries(["left", "right", "top", "bottom"].map(side =>
      [side, insets[side] + Math.max(...values.map(value => value[side]))])) : null;
  }
  function renderSurface(document, images, spec, current, decoration, width, height, options, pixelRatio) {
    if ((!current && !decoration) || width <= 0 || height <= 0) return null;
    const dpr = Math.min(4, positive(pixelRatio));
    const canvas = canvasFor(document, options, Math.max(1, Math.ceil(width * dpr)), Math.max(1, Math.ceil(height * dpr)));
    const context = canvas.getContext("2d");
    requireValue(context, "Canvas is unavailable");
    context.scale(dpr, dpr);
    const insets = faceInsets(spec, options.insets), box = { x: insets.left, y: insets.top, width: width - insets.left - insets.right, height: height - insets.top - insets.bottom };
    if (box.width <= 0 || box.height <= 0) return null;
    if (current) drawImage(context, images.get(current.ref), current, box, options);
    if (decoration) {
      const gap = 5 * positive(options.pxPerDp), w = width * 0.4, h = height * 0.72;
      drawImage(context, images.get(decoration.ref), decoration, { x: box.x + box.width - w - gap, y: box.y + box.height - h - gap, width: w, height: h }, options);
    }
    return canvas;
  }

  /**
   * Paint the same decoded surfaces into a share/export canvas. x/y are destination coordinates;
   * widths and insets use that canvas's coordinate units. The target is untouched on load failure.
   * Optional drawBase(ctx, {selection,current,decoration,box}) runs on the target immediately before
   * successful art: use it to retain the base under pressed-only skins and space decorations.
   * drawBase is not called when no art can be rendered; the caller then draws its usual fallback.
   */
  async function paintToCanvas(context, spec, options = {}) {
    let selection = selectImages(spec, () => false);
    const failure = () => ({ painted: false, current: null, selection, decoration: null, labelPadding: null });
    try {
      if (!context || typeof context.drawImage !== "function" || typeof options.resolveAsset !== "function") return failure();
      const width = Math.max(0, finite(options.width, 0)), height = Math.max(0, finite(options.height, 0));
      if (!width || !height) return failure();
      const document = options.document || context.canvas?.ownerDocument || root.document;
      const loaded = await loadSelection(spec, options, document);
      selection = loaded.selection;
      const current = selectedImage(spec, selection, !!options.pressed, options.selected === undefined ? !!spec.selectedState : !!options.selected);
      const decoration = selection.decoration;
      // KeyView reserves content from both normal and pressed art even while only the base fill is visible.
      const labelPadding = labelPaddingFor(loaded.images, selection, spec, width, height, options);
      if (!current && !decoration) return { ...failure(), labelPadding };
      const canvas = renderSurface(document, loaded.images, spec, current, decoration, width, height, options, options.pixelRatio || 1);
      if (!canvas) return failure();
      const box = { x: finite(options.x, 0), y: finite(options.y, 0), width, height };
      if (typeof options.drawBase === "function") options.drawBase(context, { selection, current, decoration, labelPadding, box });
      context.drawImage(canvas, box.x, box.y, width, height);
      return { painted: true, current, selection, decoration, labelPadding };
    } catch (_) { return failure(); }
  }

  /**
   * apply(element, spec, {resolveAsset(ref), insets?, patchScale?, width?, height?})
   * Resolver returns URL or {url, filename?, bytes?, blob?}; source URLs are never revoked.
   * The returned controller owns only background image/position/repeat/size/origin/clip.
   * Caller owns base colors, selected/press highlights, typography and normal layout geometry.
   * ready resolves selection (including decode failure fallback), never rejects.
   * onPaint({painted,current,decoration,selection,labelPadding,pressed,selected}) runs after each paint or
   * restoration; hide caller-owned key fills only when painted && current is non-null.
   * A pressed-only skin overlays the original key fill, as on Android.
   */
  function apply(element, spec, options = {}) {
    if (!element || !element.style) throw new TypeError("Expected a styled element");
    if (typeof options.resolveAsset !== "function") throw new TypeError("Expected resolveAsset(ref)");
    live.get(element)?.dispose();
    options = { ...options };
    const document = element.ownerDocument || root.document;
    const properties = ["backgroundImage", "backgroundSize", "backgroundPosition", "backgroundRepeat", "backgroundOrigin", "backgroundClip"];
    const original = Object.fromEntries(properties.map(name => [name, element.style[name] || ""]));
    let disposed = false, pressed = false, selected = !!spec.selectedState, result = selectImages(spec, () => false), rendered = false;
    let images = new Map();
    const removers = [], pointers = new Set();
    function notifyPaint() {
      try {
        const { width, height } = size();
        const labelPadding = !disposed && width > 0 && height > 0
          ? labelPaddingFor(images, result, spec, width, height, options) : null;
        options.onPaint?.({ painted: rendered, current: rendered ? currentImage() : null, decoration: rendered ? result.decoration : null, selection: result, labelPadding, pressed, selected });
      } catch (_) {}
    }
    const restore = () => {
      if (rendered) properties.forEach(name => { element.style[name] = original[name]; });
      rendered = false; notifyPaint();
    };
    const size = () => {
      const bounds = element.getBoundingClientRect?.() || {};
      return { width: Math.max(0, finite(options.width, element.clientWidth || bounds.width || 0)), height: Math.max(0, finite(options.height, element.clientHeight || bounds.height || 0)) };
    };
    function currentImage() { return selectedImage(spec, result, pressed, selected); }
    function paint() {
      if (disposed) return;
      const current = currentImage(), decoration = result.decoration, { width, height } = size();
      if ((!current && !decoration) || !width || !height) { restore(); return; }
      try {
        const canvas = renderSurface(document, images, spec, current, decoration, width, height, options, positive(options.pixelRatio, root.devicePixelRatio || 1));
        if (!canvas) { restore(); return; }
        const dataUrl = canvas.toDataURL("image/png");
        element.style.backgroundImage = 'url("' + dataUrl + '")';
        element.style.backgroundSize = "100% 100%";
        element.style.backgroundPosition = "center";
        element.style.backgroundRepeat = "no-repeat";
        element.style.backgroundOrigin = "border-box";
        element.style.backgroundClip = "border-box";
        rendered = true;
        notifyPaint();
      } catch (_) { restore(); }
    }
    function listen(target, name, listener) {
      if (!target?.addEventListener) return;
      target.addEventListener(name, listener);
      removers.push(() => target.removeEventListener(name, listener));
    }
    function release(event) {
      if (!pointers.delete(event.pointerId)) return;
      pressed = pointers.size > 0; paint();
    }
    const controller = {
      ready: null,
      get selection() { return result; },
      get painted() { return rendered; },
      setPressed(value) { pressed = !!value; paint(); },
      setSelected(value) { selected = !!value; paint(); },
      resize(width, height) {
        if (Number.isFinite(width)) options.width = width;
        if (Number.isFinite(height)) options.height = height;
        paint();
      },
      labelPadding(visible = false) {
        const { width, height } = size();
        return labelPaddingFor(images, result, spec, width, height, options, visible);
      },
      dispose() {
        if (disposed) return;
        disposed = true; removers.splice(0).forEach(remove => remove()); pointers.clear(); restore();
        if (live.get(element) === controller) live.delete(element);
      }
    };
    live.set(element, controller);
    if (options.listen !== false) {
      listen(element, "pointerdown", event => {
        if (event.button != null && event.button !== 0) return;
        pointers.add(event.pointerId); pressed = true; paint();
      });
      const view = document?.defaultView || root;
      listen(view, "pointerup", release); listen(view, "pointercancel", release);
      listen(element, "lostpointercapture", release);
      listen(view, "blur", () => { pointers.clear(); pressed = false; paint(); });
    }
    if (options.observeResize !== false && typeof root.ResizeObserver === "function") {
      const observer = new root.ResizeObserver(() => paint());
      observer.observe(element); removers.push(() => observer.disconnect());
    }
    controller.ready = loadSelection(spec, options, document).then(loaded => {
      if (disposed) return null;
      images = loaded.images; result = loaded.selection;
      paint();
      return result;
    });
    return controller;
  }

  root.F5aThemeSurfacePreview = { resolveKeySpec, resolveSurfaceSpec, selectImages, parseNinePatch, parsePngNinePatch,
    axisSegments, patchPadding, drawPatch, faceInsets, apply, paintToCanvas, clearCache() { imageCache.clear(); } };
})(typeof window !== "undefined" ? window : globalThis);
