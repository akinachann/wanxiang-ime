#include "stdafx.h"
#include "EditSession.h"
#include "WeaselTSF.h"
#include <initguid.h>  // Define GUID_PROP_INPUTSCOPE in this file.
#include <inputscope.h>

static BOOL IsRangeCovered(TfEditCookie ec,
                           ITfRange* pRangeTest,
                           ITfRange* pRangeCover) {
  LONG lResult;

  if (pRangeCover->CompareStart(ec, pRangeTest, TF_ANCHOR_START, &lResult) !=
          S_OK ||
      lResult > 0)
    return FALSE;
  if (pRangeCover->CompareEnd(ec, pRangeTest, TF_ANCHOR_END, &lResult) !=
          S_OK ||
      lResult < 0)
    return FALSE;
  return TRUE;
}

namespace {
bool IsPrivateEditor(ITfContext* context,
                     TfEditCookie cookie,
                     ITfRange* range) {
  com_ptr<ITfReadOnlyProperty> property;
  CComVariant value;
  if (FAILED(context->GetAppProperty(GUID_PROP_INPUTSCOPE, &property)) ||
      !property || FAILED(property->GetValue(cookie, range, &value)) ||
      value.vt != VT_UNKNOWN || !value.punkVal) {
    return false;
  }
  com_ptr<ITfInputScope> scope;
  if (FAILED(value.punkVal->QueryInterface(IID_PPV_ARGS(&scope))))
    return false;
  InputScope* values = nullptr;
  UINT count = 0;
  const HRESULT scopes_result = scope->GetInputScopes(&values, &count);
  const std::unique_ptr<InputScope, decltype(&CoTaskMemFree)> cleanup(
      values, CoTaskMemFree);
  if (FAILED(scopes_result) || !values)
    return false;
  for (UINT i = 0; i < count; ++i) {
    const auto type = values[i];
    if (type == IS_PRIVATE || type == IS_PASSWORD ||
        type == IS_NUMERIC_PASSWORD || type == IS_NUMERIC_PIN ||
        type == IS_ALPHANUMERIC_PIN || type == IS_ALPHANUMERIC_PIN_SET) {
      return true;
    }
  }
  return false;
}

std::optional<std::wstring> ReadAdjacentText(ITfContext* context,
                                             TfEditCookie cookie,
                                             ITfRange* insertion,
                                             TfAnchor anchor) {
  com_ptr<ITfRange> range;
  if (FAILED(insertion->Clone(&range)) ||
      FAILED(range->Collapse(cookie, anchor)))
    return std::nullopt;
  constexpr LONG window = weasel::kEditorContextWindow;
  const bool before = anchor == TF_ANCHOR_START;
  LONG shifted = 0;
  const HRESULT moved =
      before ? range->ShiftStart(cookie, -window, &shifted, nullptr)
             : range->ShiftEnd(cookie, window, &shifted, nullptr);
  if (FAILED(moved))
    return std::nullopt;
  if (!shifted) {
    // A shift can stop at a region boundary inside the document.
    com_ptr<ITfRange> boundary;
    const HRESULT found = before ? context->GetStart(cookie, &boundary)
                                 : context->GetEnd(cookie, &boundary);
    LONG order = 0;
    if (SUCCEEDED(found) && boundary &&
        SUCCEEDED(range->CompareStart(cookie, boundary, anchor, &order)) &&
        order == 0) {
      return std::wstring();
    }
    return std::nullopt;
  }
  WCHAR text[window];
  ULONG length = 0;
  if (FAILED(range->GetText(cookie, 0, text, window, &length)) || length == 0 ||
      length > window) {
    return std::nullopt;
  }
  return std::wstring(text, length);
}

class CReadEditorContext : public CEditSession {
 public:
  CReadEditorContext(WeaselTSF* service,
                     ITfContext* context,
                     ITfComposition* composition)
      : CEditSession(service, context), composition_(composition) {}

  STDMETHODIMP DoEditSession(TfEditCookie cookie) override {
    TF_SELECTION selection{};
    ULONG fetched = 0;
    if (FAILED(_pContext->GetSelection(cookie, TF_DEFAULT_SELECTION, 1,
                                       &selection, &fetched)) ||
        fetched != 1 || !selection.range) {
      return E_FAIL;
    }
    com_ptr<ITfRange> insertion;
    insertion.Attach(selection.range);
    if (IsPrivateEditor(_pContext, cookie, insertion))
      return S_OK;
    BOOL empty = FALSE;
    if (SUCCEEDED(insertion->IsEmpty(cookie, &empty)))
      editor.selection = empty ? weasel::EditorSelection::Caret
                               : weasel::EditorSelection::Range;
    if (composition_) {
      com_ptr<ITfRange> composition_range;
      if (SUCCEEDED(composition_->GetRange(&composition_range)) &&
          composition_range &&
          IsRangeCovered(cookie, insertion, composition_range)) {
        insertion = composition_range;
      }
    }
    editor.before =
        ReadAdjacentText(_pContext, cookie, insertion, TF_ANCHOR_START);
    editor.after =
        ReadAdjacentText(_pContext, cookie, insertion, TF_ANCHOR_END);
    return S_OK;
  }

  weasel::EditorContext editor;

 private:
  com_ptr<ITfComposition> composition_;
};
}  // namespace

void WeaselTSF::_InvalidateEditorContext(bool discontinuity) {
  if (discontinuity)
    ++_editorContextId;
  _editorContextDirty = true;
}

std::optional<weasel::EditorContext> WeaselTSF::_CaptureEditorContext(
    ITfContext* context) {
  if (_editorContextSource != context) {
    _editorContextSource = context;
    _InvalidateEditorContext(true);
  }
  if (!_editorContextDirty)
    return std::nullopt;
  _editorContextDirty = false;
  weasel::EditorContext unknown;
  unknown.id = _editorContextId;
  if (!context || _pTextEditSinkContext != context ||
      _dwTextEditSinkCookie == TF_INVALID_COOKIE) {
    return unknown;
  }
  // A pending TSF commit can still own the previous composition range.
  if (_async_edit && !_status.composing && _IsComposing()) {
    _editorContextDirty = true;
    return unknown;
  }
  com_ptr<CReadEditorContext> read;
  read.Attach(new CReadEditorContext(this, context, _pComposition));
  HRESULT result = E_FAIL;
  const HRESULT request = context->RequestEditSession(
      _tfClientId, read, TF_ES_SYNC | TF_ES_READ, &result);
  if (unknown.id != _editorContextId || _editorContextSource != context)
    return std::nullopt;
  if (request != S_OK || result != S_OK)
    return unknown;
  read->editor.id = _editorContextId;
  return std::move(read->editor);
}

STDMETHODIMP WeaselTSF::OnEndEdit(ITfContext* pContext,
                                  TfEditCookie ecReadOnly,
                                  ITfEditRecord* pEditRecord) {
  BOOL fSelectionChanged = FALSE;
  if (pEditRecord->GetSelectionStatus(&fSelectionChanged) != S_OK)
    fSelectionChanged = FALSE;
  if (pContext == _pTextEditSinkContext) {
    com_ptr<IEnumTfRanges> changes;
    com_ptr<ITfRange> changed_range;
    const bool text_changed =
        pEditRecord->GetTextAndPropertyUpdates(TF_GTP_INCL_TEXT, nullptr, 0,
                                               &changes) == S_OK &&
        changes && changes->Next(1, &changed_range, nullptr) == S_OK;
    if (fSelectionChanged || text_changed) {
      BOOL own_edit = FALSE;
      pContext->InWriteSession(_tfClientId, &own_edit);
      if (!own_edit || !_IsComposing())
        _InvalidateEditorContext(!own_edit);
    }
  }

  /* did the selection change? */
  if (fSelectionChanged) {
    if (_IsComposing()) {
      /* if the caret moves out of composition range, stop the composition */
      TF_SELECTION tfSelection{};
      ULONG cFetched;

      if (pContext->GetSelection(ecReadOnly, TF_DEFAULT_SELECTION, 1,
                                 &tfSelection, &cFetched) == S_OK &&
          cFetched == 1) {
        com_ptr<ITfRange> selection_range;
        selection_range.Attach(tfSelection.range);
        com_ptr<ITfRange> pRangeComposition;
        if (selection_range &&
            _pComposition->GetRange(&pRangeComposition) == S_OK &&
            pRangeComposition) {
          if (!IsRangeCovered(ecReadOnly, selection_range, pRangeComposition))
            _EndComposition(pContext, true);
        }
      }
    }
  }

  return S_OK;
}

STDMETHODIMP WeaselTSF::OnLayoutChange(ITfContext* pContext,
                                       TfLayoutCode lcode,
                                       ITfContextView* pContextView) {
  if (!_IsComposing())
    return S_OK;

  if (pContext != _pTextEditSinkContext)
    return S_OK;

  if (lcode == TF_LC_CHANGE)
    _UpdateCompositionWindow(pContext);
  return S_OK;
}

BOOL WeaselTSF::_InitTextEditSink(com_ptr<ITfDocumentMgr> pDocMgr) {
  com_ptr<ITfSource> pSource;
  BOOL fRet;
  _editorContextSource = nullptr;
  _InvalidateEditorContext(true);

  /* clear out any previous sink first */
  if (_dwTextEditSinkCookie != TF_INVALID_COOKIE) {
    _pTextEditSinkContext->QueryInterface(&pSource);
    if (pSource != nullptr) {
      pSource->UnadviseSink(_dwTextEditSinkCookie);
      pSource->UnadviseSink(_dwTextLayoutSinkCookie);
    }
    _pTextEditSinkContext = nullptr;
    _dwTextEditSinkCookie = TF_INVALID_COOKIE;
  }
  if (pDocMgr == NULL)
    return TRUE;

  if (pDocMgr->GetTop(&_pTextEditSinkContext) != S_OK)
    return FALSE;

  if (_pTextEditSinkContext == NULL)
    return TRUE;

  fRet = FALSE;

  pSource.Release();

  if (_pTextEditSinkContext->QueryInterface(IID_ITfSource, (void**)&pSource) ==
      S_OK) {
    if (pSource->AdviseSink(IID_ITfTextEditSink, (ITfTextEditSink*)this,
                            &_dwTextEditSinkCookie) == S_OK)
      fRet = TRUE;
    else
      _dwTextEditSinkCookie = TF_INVALID_COOKIE;
    if (pSource->AdviseSink(IID_ITfTextLayoutSink, (ITfTextLayoutSink*)this,
                            &_dwTextLayoutSinkCookie) == S_OK) {
      fRet = TRUE;
    } else
      _dwTextLayoutSinkCookie = TF_INVALID_COOKIE;
  }
  if (fRet == FALSE) {
    _pTextEditSinkContext = nullptr;
  }

  return fRet;
}
