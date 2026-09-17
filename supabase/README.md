# Chatter account setup

The desktop client uses Supabase Auth directly as a **public client**. Passwords are sent over
HTTPS to Supabase and are never stored by Chatter. The only persisted credential is the refresh
token, protected for the current Windows user with DPAPI.

## 1. Create/configure the Supabase project

1. Create a Supabase project.
2. In Authentication > Providers, keep Email enabled.
3. Keep **Confirm email** enabled for production.
4. Run `supabase/schema.sql` in the SQL editor.
5. In Authentication > URL Configuration, set the Site URL to the account page you want email
   links to land on. Add any explicit redirect URL used by Chatter.
6. Before production, configure custom SMTP. The hosted default mailer is intentionally limited
   and is not suitable for a public application.

## 2. Configure the desktop client

Open `src/net/SupabaseConfig.h` and set:

- `kSupabaseProjectUrl` to the project's HTTPS URL.
- `kSupabasePublishableKey` to the project's **publishable** client key (`sb_publishable_...`).
- optionally `kSupabaseRedirectUrl` to your HTTPS account callback/reset page.

Never put a `service_role` key, database password, SMTP password, or secret key in the desktop
client. A publishable key is expected to ship with a public client; authorization is enforced by
Supabase Auth and Row Level Security.

For local testing without editing the header, environment variables override the compiled values:

- `CHATTER_SUPABASE_URL`
- `CHATTER_SUPABASE_PUBLISHABLE_KEY`
- `CHATTER_SUPABASE_ANON_KEY` (legacy fallback)
- `CHATTER_SUPABASE_REDIRECT_URL`

## 3. Email flows

Signup sends `username` as Auth user metadata. The database trigger creates `public.profiles` in
the same transaction and enforces a case-insensitive unique username.

With email confirmation enabled, signup does not create a desktop session. The user clicks the
email link, returns to Chatter, and signs in. Resend verification is supported in the Account page.

Password recovery emails are also supported. The final password-change UI belongs at the Site
URL/redirect page configured in Supabase; the desktop never needs a service key for it.
