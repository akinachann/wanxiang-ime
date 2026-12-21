/* Bind native theme surfaces to the editor's existing preview; never mutate documents. */
(function (root) {
  'use strict';
  let disposers = [];
  function reset() { disposers.splice(0).forEach(dispose => dispose()); }
  function keyGroup(base) {
    return ({ Number: 'number', NumberRow: 'number-row', ExpandedCandidate: 'candidate-navigation' })[base] || 'text';
  }
  function findSource(rows, row, index) {
    return rows?.[row]?.find((key, position) => (key.__workspaceIndex ?? key.__dupOf ?? position) === index);
  }
  // KeyView.ninePatchHintArea / fitNinePatchHint: keep each edge anchor inside both states.
  function fitHint(padding, geometry) {
    if (!padding) return null;
    const { width, height, scale = 1, position, labelHeight, topInset = 0, safeH = 0, twoLabels, directional } = geometry;
    const leftEdge = Math.max(0, padding.left + scale), rightEdge = Math.min(width, width - padding.right - scale);
    const topEdge = Math.max(0, padding.top + scale), bottomEdge = Math.min(height, height - padding.bottom - scale);
    const top = Math.max(topEdge, topInset), bottom = Math.min(bottomEdge, height - 2 * scale);
    const lane = (bottomEdge - topEdge) / (directional ? 3 : twoLabels ? 2 : 1);
    const labelH = Math.max(0, Math.min(labelHeight, bottom - top, lane));
    const left = Math.max(leftEdge, safeH), right = Math.min(rightEdge, width - safeH);
    return { left, top: position.startsWith('bottom-') ? bottom - labelH : top,
      width: Math.max(0, right - left), height: labelH, hidden: right <= left || labelH <= 0 };
  }
  function hasImages(spec) { return ['normal', 'pressed', 'selected', 'decoration'].some(name => spec[name]?.length); }
  function bind(host, options) {
    reset();
    const api = root.F5aThemeSurfacePreview;
    if (!api || !host) return;
    const fields = options.themeFields || {};
    if (!Object.keys(fields.surfaceImages || {}).length && !Object.keys(fields.keySurfaceImages || {}).length) return;
    const scale = options.pxPerDp || 1;
    const common = { resolveAsset: options.resolveAsset, pxPerDp: scale, patchScale: scale };
    const group = keyGroup(options.baseName);
    const keyControllers = new Map();
    let faceRefreshPending = false;
    const pointers = new Map();
    const listen = (target, name, handler) => {
      target.addEventListener(name, handler);
      disposers.push(() => target.removeEventListener(name, handler));
    };
    host.querySelectorAll('.layout-key[data-preview-row], .layout-key[data-preview-aux-key]').forEach(keyNode => {
      const auxiliary = keyNode.hasAttribute('data-preview-aux-key');
      const index = Number(auxiliary ? keyNode.dataset.previewAuxKey : keyNode.dataset.previewKey);
      const row = Number(keyNode.dataset.previewRow);
      const source = auxiliary ? options.auxKeys?.[index] : findSource(options.rows, row, index);
      if (!source || source.type === 'PlaceholderKey' || keyNode.classList.contains('text-editor-key')) return;
      const active = options.resolveKey ? options.resolveKey(source) : { key: source, appearanceKey: source };
      const appearance = active.appearanceKey || source;
      const address = auxiliary ? group + '/aux/' + (index + 1) : group + '/' + (row + 1) + '/' + (index + 1);
      const spec = api.resolveKeySpec(fields, { ...appearance, keyAddress: address });
      if (!hasImages(spec)) return;
      const layer = keyNode.ownerDocument.createElement('span');
      layer.className = 'theme-key-surface-layer';
      layer.setAttribute('aria-hidden', 'true');
      const gap = Math.max(0, Number(options.keyHGap) || 0) * scale;
      if (spec.joinLeft) layer.style.left = -gap + 'px';
      if (spec.joinRight) layer.style.right = -gap + 'px';
      keyNode.classList.add('theme-key-surface-host');
      keyNode.appendChild(layer);
      const hints = Array.from(keyNode.querySelectorAll('.layout-key-native-alt'));
      const savedHintStyles = hints.map(node => node.getAttribute('style'));
      const originalColor = keyNode.style.color, originalIconColor = keyNode.style.getPropertyValue('--preview-icon-color');
      const main = keyNode.querySelector('.layout-key-main');
      const mainStyle = main?.getAttribute('style') || '';
      const mainInset = keyNode.style.getPropertyValue('--preview-main-bottom-inset');
      const labelContext = keyNode.ownerDocument.createElement('canvas').getContext('2d');
      const controller = api.apply(layer, spec, { ...common, listen: false,
        onPaint(status) {
          const normal = status.painted && !!status.selection.normal;
          keyNode.classList.toggle('theme-key-surface-normal', normal);
          keyNode.dataset.themeSurface = status.painted ? (status.current?.slot || status.current?.source || 'decoration') : '';
          const colors = options.surfaceColors?.(appearance, normal && spec.baseSlot === 'LETTER');
          if (colors) {
            const changedIcon = keyNode.style.getPropertyValue('--preview-icon-color') !== colors.iconCss;
            keyNode.style.color = colors.textCss;
            keyNode.style.setProperty('--preview-icon-color', colors.iconCss);
            if (changedIcon && options.refreshKeyFaces && !faceRefreshPending) {
              faceRefreshPending = true;
              root.requestAnimationFrame(() => { faceRefreshPending = false; if (host.isConnected) options.refreshKeyFaces(); });
            }
          }
          keyNode.style.setProperty('--preview-main-bottom-inset', mainInset);
          if (main) main.setAttribute('style', mainStyle);
          hints.forEach((node, index) => {
            node.setAttribute('style', savedHintStyles[index] || '');
            if (colors) node.style.color = colors.altTextCss;
            if (!status.labelPadding) return;
            const padding = { ...status.labelPadding,
              left: status.labelPadding.left - (spec.joinLeft ? gap : 0), right: status.labelPadding.right - (spec.joinRight ? gap : 0) };
            const style = root.getComputedStyle(node);
            const position = Array.from(node.classList).find(name => name.startsWith('native-alt-'))?.slice(11) || 'top-right';
            const area = fitHint(padding, { width: keyNode.clientWidth, height: keyNode.clientHeight, scale, position,
              labelHeight: parseFloat(style.getPropertyValue('--native-label-height')) || 14 * scale,
              topInset: parseFloat(style.getPropertyValue('--native-label-top')) || 0,
              safeH: parseFloat(root.getComputedStyle(keyNode).getPropertyValue('--preview-label-safe-h')) || 0,
              twoLabels: hints.length > 1, directional: !!(active.key?.swipeUp || active.key?.swipeDown) });
            if (area.hidden) { node.style.visibility = 'hidden'; return; }
            if (position === 'bottom-center' && keyNode.classList.contains('preview-alt-moves-main') && main) {
              keyNode.style.setProperty('--preview-main-bottom-inset', (keyNode.clientHeight - area.top) + 'px');
              // Reuse AutoScale-style measurement for both font size and line box after the anchor moves.
              options.fitMainLabel?.(main);
            }
            node.style.left = area.left + 'px'; node.style.right = 'auto';
            node.style.top = area.top + 'px'; node.style.bottom = 'auto';
            node.style.width = area.width + 'px'; node.style.maxWidth = area.width + 'px'; node.style.height = area.height + 'px';
            node.style.lineHeight = area.height + 'px'; node.style.margin = '0';
            const base = parseFloat(style.fontSize) || 10.666667 * scale;
            if (labelContext) labelContext.font = style.font;
            const textWidth = labelContext?.measureText(node.textContent || '').width || 1;
            node.style.fontSize = Math.min(base, area.height, base * area.width / Math.max(1, textWidth)) + 'px';
          });
        }
      });
      keyControllers.set(keyNode, controller);
      disposers.push(() => {
        controller.dispose(); layer.remove();
        hints.forEach((node, index) => node.setAttribute('style', savedHintStyles[index] || ''));
        keyNode.style.setProperty('--preview-main-bottom-inset', mainInset);
        if (main) main.setAttribute('style', mainStyle);
        keyNode.style.color = originalColor; keyNode.style.setProperty('--preview-icon-color', originalIconColor);
        keyNode.classList.remove('theme-key-surface-host', 'theme-key-surface-normal');
        delete keyNode.dataset.themeSurface;
      });
    });
    listen(host, 'pointerdown', event => {
      if (event.button != null && event.button !== 0) return;
      const node = event.target.closest?.('.layout-key');
      const controller = keyControllers.get(node);
      if (controller) { pointers.set(event.pointerId, controller); controller.setPressed(true); }
    });
    const release = event => {
      const controller = pointers.get(event.pointerId);
      pointers.delete(event.pointerId);
      if (controller && ![...pointers.values()].includes(controller)) controller.setPressed(false);
    };
    listen(root, 'pointerup', release);
    listen(root, 'pointercancel', release);
    listen(root, 'blur', () => { keyControllers.forEach(controller => controller.setPressed(false)); pointers.clear(); });

    function bindSurface(node, role, extra = {}, bucket = disposers) {
      const spec = api.resolveSurfaceSpec(fields, role, extra);
      if (!hasImages(spec)) return;
      const controller = api.apply(node, spec, { ...common,
        onPaint(status) {
          node.classList.toggle('theme-surface-painted', status.painted && !!status.current);
          node.dataset.themeSurface = status.painted ? role : '';
        }
      });
      bucket.push(() => { controller.dispose(); node.classList.remove('theme-surface-painted'); delete node.dataset.themeSurface; });
    }
    host.querySelectorAll('.kb-tb-shell').forEach(node => bindSurface(node, 'BAR'));
    host.querySelectorAll('.kb-tb-btn, .kb-tb-circle, .text-editor-titlebar .te-btn').forEach(node => bindSurface(node, 'TOOL'));
    host.ownerDocument.querySelectorAll('[data-theme-sample]').forEach(node => bindSurface(node, node.dataset.themeSample, { selected: node.dataset.selected === 'true' }));
    const symbolHost = host.querySelector('.symbol-preview-content');
    if (symbolHost) {
      let symbolDisposers = [];
      function bindSymbols() {
        symbolDisposers.splice(0).forEach(dispose => dispose());
        symbolHost.querySelectorAll('.sym-pv-cell').forEach(node => bindSurface(node, 'SYMBOL', {}, symbolDisposers));
        symbolHost.querySelectorAll('.sym-pv-group').forEach(node => bindSurface(node.querySelector('.sym-pv-group-fill') || node, 'SYMBOL', { selected: node.classList.contains('sym-pv-group-sel') }, symbolDisposers));
        symbolHost.querySelectorAll('.sym-pv-hotkey, .sym-pv-action').forEach(node => bindSurface(node, 'TOOL', { barStyle: false }, symbolDisposers));
      }
      bindSymbols();
      if (typeof root.MutationObserver === 'function') {
        const observer = new root.MutationObserver(bindSymbols);
        observer.observe(symbolHost, { childList: true, subtree: true });
        disposers.push(() => observer.disconnect());
      }
      disposers.push(() => symbolDisposers.splice(0).forEach(dispose => dispose()));
    }
  }
  root.F5aThemePreviewBindings = { bind, reset, keyGroup, findSource, fitHint };
})(typeof window !== 'undefined' ? window : globalThis);
