#include <EditorContextWire.h>
#include <cassert>

int main() {
  using namespace weasel;
  EditorContext context;
  context.id = 0x8abcdef034567812ULL;
  context.before = L"";
  context.after = std::wstring{L'\x540e', L'\0', L'!'};
  context.selection = EditorSelection::Range;

  const auto payload = EncodeEditorContext(context);
  const auto decoded = DecodeEditorContext(payload);
  assert(decoded && decoded->id == context.id);
  assert(decoded->before == context.before && decoded->after == context.after);
  assert(decoded->selection == EditorSelection::Range);
  assert(!DecodeEditorContext({}));
  assert(!DecodeEditorContext(
      std::wstring_view(payload).substr(0, payload.size() - 1)));
  assert(!DecodeEditorContext(payload + L"extra"));
  auto malformed = payload;
  malformed[1] = 3;
  assert(!DecodeEditorContext(malformed));
  malformed = payload;
  malformed[2] = kEditorContextWindow + 1;
  assert(!DecodeEditorContext(malformed));

  context.before.reset();
  context.after = L"";
  const auto boundary = EncodeEditorContext(context);
  assert(boundary[2] == 0xffff && boundary[3] == 0);
  const auto empty = DecodeEditorContext(boundary);
  assert(empty && !empty->before && empty->after && empty->after->empty());

  context.after = std::wstring(kEditorContextWindow, L'a');
  const auto full = DecodeEditorContext(EncodeEditorContext(context));
  assert(full && !full->before && full->after == context.after);

  context.after->push_back(L'a');
  const auto unknown = DecodeEditorContext(EncodeEditorContext(context));
  assert(unknown && !unknown->before && !unknown->after);
}
