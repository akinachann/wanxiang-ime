#include "stdafx.h"
#include "Deserializer.h"
#include "Configurator.h"

using namespace weasel;

Deserializer::Ptr Configurator::Create(ResponseParser* pTarget) {
  return Deserializer::Ptr(new Configurator(pTarget));
}

Configurator::Configurator(ResponseParser* pTarget) : Deserializer(pTarget) {}

Configurator::~Configurator() {}

void Configurator::Store(Deserializer::KeyType const& key,
                         std::wstring const& value) {
  auto* config = m_pTarget->p_config;
  if (!config || key.size() < 2)
    return;
  if (key[1] == L"inline_preedit") {
    config->inline_preedit = !value.empty() && value != L"0";
  } else if (key[1] == L"inline_candidate_anchor") {
    if (const auto anchor = ParseInlineCandidateAnchorWireValue(value))
      config->inline_candidate_anchor = *anchor;
  }
}
