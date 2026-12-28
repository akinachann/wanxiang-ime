#include "stdafx.h"
#include "WeaselTSF.h"
#include "CandidateList.h"
#include "ResponseParser.h"

STDMETHODIMP WeaselTSF::DoEditSession(TfEditCookie ec) {
  // get commit string from server
  std::wstring commit;
  weasel::Config config;
  auto context = std::make_shared<weasel::Context>();
  weasel::ResponseParser parser(&commit, context.get(), &_status, &config,
                                &_cand->style());

  bool ok = m_client.GetResponseData(std::ref(parser));

  _UpdateLanguageBar(_status);

  if (ok) {
    _inlineCandidateAnchor = config.inline_preedit
                                 ? config.inline_candidate_anchor
                                 : weasel::InlineCandidateAnchor::Auto;
    _pendingUIContext = _status.composing ? context : nullptr;
    _pendingUIStatus = _status;
    bool compositionEnded = false;
    if (!commit.empty()) {
      _InvalidateEditorContext(false);
      // An auto-commit can also carry fresh preedit. Commit the old range
      // before scheduling the replacement composition.
      if (!_IsComposing()) {
        _StartComposition(_pEditSessionContext, false);
      }
      _InsertText(_pEditSessionContext, commit);
      // Keep the candidate UI alive while the replacement composition is
      // being created; otherwise the key-down path destroys the old window
      // and the new one cannot be positioned until key-up.
      _EndComposition(_pEditSessionContext, false, !_status.composing);
      compositionEnded = true;
      _committed = TRUE;
    } else {
      _committed = FALSE;
    }
    if (_status.composing) {
      if (compositionEnded || !_IsComposing()) {
        _StartComposition(_pEditSessionContext, true,
                          config.inline_preedit ? context : nullptr);
      } else if (config.inline_preedit) {
        _ShowInlinePreedit(_pEditSessionContext, context);
      } else {
        _UpdateCompositionWindow(_pEditSessionContext);
      }
    } else if (_IsComposing()) {
      _EndComposition(_pEditSessionContext, true);
    }
  }

  if (!ok || !_status.composing)
    _UpdateUI(*context, _status);

  return TRUE;
}
