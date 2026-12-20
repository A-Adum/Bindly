// Chatter - compile-time Supabase public client configuration.
//
// The project URL and publishable key are intentionally public client values. NEVER put
// a service_role key, database password, SMTP credential, or any other server secret here.
// Environment variables with the same meaning override these constants for local testing:
//   CHATTER_SUPABASE_URL
//   CHATTER_SUPABASE_PUBLISHABLE_KEY
//   CHATTER_SUPABASE_ANON_KEY  (legacy fallback)
//   CHATTER_SUPABASE_REDIRECT_URL
#pragma once

namespace chatter::net {

inline constexpr wchar_t kSupabaseProjectUrl[] = L"";
inline constexpr wchar_t kSupabasePublishableKey[] = L"";
// Optional. If empty, Supabase uses the Auth Site URL configured for the project when it sends
// recovery/confirmation links. Set this to your HTTPS account callback once one exists.
inline constexpr wchar_t kSupabaseRedirectUrl[] = L"";

}  // namespace chatter::net
