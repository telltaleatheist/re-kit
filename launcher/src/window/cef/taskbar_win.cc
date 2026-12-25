#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#include "window/cef/taskbar_win.h"

#include <propsys.h>
#include <initguid.h>  // the keys themselves
#include <propkey.h>
#include <propvarutil.h>
#include <shellapi.h>
#include <wrl/client.h>

#include <string>

namespace rekit::window {
namespace {
using Microsoft::WRL::ComPtr;

std::wstring wide(const std::string& s) {
  std::wstring w(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0)), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
  return w;
}

bool put(IPropertyStore* s, REFPROPERTYKEY key, const std::wstring& words) {
  PROPVARIANT v;
  if (FAILED(InitPropVariantFromString(words.c_str(), &v))) return false;
  const HRESULT r = s->SetValue(key, v);
  PropVariantClear(&v);
  return SUCCEEDED(r);
}
}  // namespace

bool pins_the_launcher(HWND window, const Hello& o) {
  ComPtr<IPropertyStore> s;
  if (o.launcher.empty() || o.app_id.empty()) return true;
  if (FAILED(SHGetPropertyStoreForWindow(window, IID_PPV_ARGS(&s)))) return false;
  const std::wstring program = wide(o.launcher);
  // The command counts only with a name beside it; the ID last, as the taskbar looks when that comes.
  return put(s.Get(), PKEY_AppUserModel_RelaunchCommand, L"\"" + program + L"\"") && put(s.Get(), PKEY_AppUserModel_RelaunchDisplayNameResource, wide(o.title)) &&
         put(s.Get(), PKEY_AppUserModel_RelaunchIconResource, program + L",0") && put(s.Get(), PKEY_AppUserModel_ID, wide(o.app_id));
}

void pins_nothing(HWND window) {
  ComPtr<IPropertyStore> s;
  if (FAILED(SHGetPropertyStoreForWindow(window, IID_PPV_ARGS(&s)))) return;
  PROPVARIANT none;
  PropVariantInit(&none);
  for (const PROPERTYKEY& key : {PKEY_AppUserModel_ID, PKEY_AppUserModel_RelaunchCommand, PKEY_AppUserModel_RelaunchDisplayNameResource, PKEY_AppUserModel_RelaunchIconResource}) s->SetValue(key, none);
}
}  // namespace rekit::window
