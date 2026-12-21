(function (global) {
  "use strict";

  const storageKey = "f5a-editor-preview-ripple-mode";
  const controllers = new WeakMap();
  const normalizeMode = value => value === "spread" || value === "key-only" ? value : "none";

  function attach(root, control, spreadColor) {
    if (!root || controllers.has(root)) return controllers.get(root);
    const doc = root.ownerDocument;
    const host = doc.defaultView;
    const reduced = host.matchMedia?.("(prefers-reduced-motion: reduce)");
    const active = new Map();
    const timers = new Map();
    const spreading = new Set();
    let mode = "none";

    function remove(node) {
      if (!node) return;
      if (timers.has(node)) host.clearTimeout(timers.get(node));
      timers.delete(node);
      spreading.delete(node);
      node.remove();
    }

    function expire(node, delay) {
      timers.set(node, host.setTimeout(() => remove(node), delay));
    }

    function layer(parent, className) {
      const node = doc.createElement("span");
      node.className = className;
      node.setAttribute("aria-hidden", "true");
      parent.appendChild(node);
      return node;
    }

    function disk(parent, x, y, radius) {
      const node = layer(parent, "preview-ripple-disk");
      node.style.left = `${x - radius}px`;
      node.style.top = `${y - radius}px`;
      node.style.width = node.style.height = `${radius * 2}px`;
      return node;
    }

    function localRipple(key, rect, event) {
      const width = key.clientWidth || rect.width;
      const height = key.clientHeight || rect.height;
      const x = Math.max(0, Math.min(width, (event.clientX - rect.left) * (key.offsetWidth || rect.width) / rect.width - (key.clientLeft || 0)));
      const y = Math.max(0, Math.min(height, (event.clientY - rect.top) * (key.offsetHeight || rect.height) / rect.height - (key.clientTop || 0)));
      const mask = layer(key, "preview-ripple-local");
      disk(mask, x, y, Math.hypot(Math.max(x, width - x), Math.max(y, height - y)));
      return mask;
    }

    function clipTranslucentCaps(wave, board, area, width, height) {
      const holes = [];
      for (const cap of board.querySelectorAll(".layout-key")) {
        if (!cap.classList.contains("border-shadow") && !cap.classList.contains("border-outline")) continue;
        const fill = cap.style.getPropertyValue("--preview-key-bg");
        const alpha = /,\s*([\d.]+)\s*\)$/.exec(fill);
        if (!alpha || !(Number(alpha[1]) > 0 && Number(alpha[1]) < 1)) continue;
        const rect = cap.getBoundingClientRect();
        const left = (rect.left - area.left) * width / area.width;
        const top = (rect.top - area.top) * height / area.height;
        const capWidth = rect.width * width / area.width;
        const capHeight = rect.height * height / area.height;
        const radius = Math.min(capWidth / 2, capHeight / 2, parseFloat(host.getComputedStyle(cap).borderTopLeftRadius) || 0);
        const right = left + capWidth;
        const bottom = top + capHeight;
        holes.push(`M${left + radius} ${top}H${right - radius}A${radius} ${radius} 0 0 1 ${right} ${top + radius}V${bottom - radius}A${radius} ${radius} 0 0 1 ${right - radius} ${bottom}H${left + radius}A${radius} ${radius} 0 0 1 ${left} ${bottom - radius}V${top + radius}A${radius} ${radius} 0 0 1 ${left + radius} ${top}Z`);
      }
      if (holes.length) wave.style.clipPath = `path(evenodd, "M0 0H${width}V${height}H0Z ${holes.join(' ')}")`;
    }

    function spreadRipple(key, rect) {
      const board = key.closest(".preview-ripple-board");
      if (!board) return null;
      const color = spreadColor() >>> 0;
      const alpha = (color >>> 24) / 255;
      const area = board.getBoundingClientRect();
      if (!alpha || !area.width || !area.height) return null;
      const width = board.clientWidth || area.width;
      const height = board.clientHeight || area.height;
      const ratioX = width / area.width;
      const ratioY = height / area.height;
      const radius = Math.max(rect.width * ratioX, rect.height * ratioY, Math.max(width, height) * 0.22);
      const duration = Math.min(820, Math.max(520, Math.round(radius / 0.44)));
      const wave = layer(board, "preview-ripple-spread");
      clipTranslucentCaps(wave, board, area, width, height);
      const circle = disk(wave, (rect.left + rect.width / 2 - area.left) * ratioX,
        (rect.top + rect.height / 2 - area.top) * ratioY, radius);
      const rgba = strength => `rgba(${(color >>> 16) & 255},${(color >>> 8) & 255},${color & 255},${alpha * strength})`;
      circle.style.background = `radial-gradient(closest-side,${rgba(1)},${rgba(0.62)} 62%,${rgba(0.12)} 99%,transparent)`;
      circle.style.animationDuration = `${duration}ms`;
      wave.style.animationDuration = `${duration + 150}ms`;
      spreading.add(wave);
      if (spreading.size > 8) remove(spreading.values().next().value);
      expire(wave, duration + 150);
      return wave;
    }

    function end(pointerId, cancelled) {
      const press = active.get(pointerId);
      if (!press) return;
      active.delete(pointerId);
      if (![...active.values()].some(other => other.key === press.key)) {
        press.key.classList.remove("pressed", "preview-ripple-static");
      }
      if (cancelled) {
        remove(press.local);
        remove(press.wave);
      } else if (press.local) {
        press.local.classList.add("preview-ripple-release");
        expire(press.local, 150);
      }
    }

    function clear() {
      for (const id of active.keys()) end(id, true);
      for (const node of timers.keys()) remove(node);
    }

    function setMode(value) {
      clear();
      mode = normalizeMode(value);
      root.dataset.rippleMode = mode;
      if (control) control.value = mode;
    }

    function down(event) {
      if (event.defaultPrevented || event.button !== 0) return;
      const key = event.target?.closest?.(".layout-key");
      if (!key || !root.contains(key) || key.classList.contains("placeholder-key-ghost") ||
          key.closest('[aria-hidden="true"]')) return;
      const rect = key.getBoundingClientRect();
      if (!rect.width || !rect.height) return;
      end(event.pointerId, true);
      key.classList.add("pressed");
      const steady = mode === "none" || reduced?.matches;
      if (steady) key.classList.add("preview-ripple-static");
      active.set(event.pointerId, { key, rect, local: steady ? null : localRipple(key, rect, event),
        wave: !steady && mode === "spread" ? spreadRipple(key, rect) : null });
    }

    function move(event) {
      const press = active.get(event.pointerId);
      if (!press) return;
      const { left, top, width, height } = press.rect;
      if (!root.contains(press.key) || event.clientX < left || event.clientX >= left + width ||
          event.clientY < top || event.clientY >= top + height) end(event.pointerId, true);
    }

    let saved;
    try { saved = host.localStorage.getItem(storageKey); } catch (_) {}
    setMode(saved);
    control?.addEventListener("change", () => {
      setMode(control.value);
      try { host.localStorage.setItem(storageKey, mode); } catch (_) {}
    });
    root.addEventListener("pointerdown", down, { passive: true });
    root.addEventListener("pointerleave", event => end(event.pointerId, true));
    root.addEventListener("dragstart", clear);
    host.addEventListener("pointermove", move, { capture: true, passive: true });
    host.addEventListener("pointerup", event => end(event.pointerId, false), true);
    host.addEventListener("pointercancel", event => end(event.pointerId, true), true);
    host.addEventListener("lostpointercapture", event => end(event.pointerId, true), true);
    host.addEventListener("blur", clear);
    host.addEventListener("resize", clear);
    host.addEventListener("pagehide", clear);
    doc.addEventListener("visibilitychange", () => { if (doc.hidden) clear(); });
    reduced?.addEventListener?.("change", clear);
    const controller = { clear };
    controllers.set(root, controller);
    return controller;
  }

  global.F5aPreviewRipple = { attach, reset: root => controllers.get(root)?.clear() };
})(window);
