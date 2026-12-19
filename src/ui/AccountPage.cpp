#include "ui/Pages.h"

#include <algorithm>
#include <windows.h>

#include "core/StringUtil.h"
#include "net/AuthManager.h"

namespace chatter::ui {
namespace {

ButtonOpts Primary(bool enabled = true) {
  ButtonOpts options;
  options.variant = ButtonVariant::Primary;
  options.enabled = enabled;
  return options;
}

ButtonOpts Ghost(bool enabled = true) {
  ButtonOpts options;
  options.variant = ButtonVariant::Ghost;
  options.enabled = enabled;
  return options;
}

void Field(Context& ui, Id id, Rect& area, std::wstring_view label, std::wstring* value,
           std::wstring_view placeholder, bool enabled, bool password = false,
           size_t maxLength = 256) {
  ui.Text(area.CutTop(22.0f), label, {FontRole::SmallStrong, theme::kTextDim});
  TextBoxOpts opts;
  opts.placeholder = std::wstring(placeholder);
  opts.enabled = enabled;
  opts.password = password;
  opts.maxLength = maxLength;
  ui.TextBox(id, area.CutTop(32.0f), value, opts);
  area.CutTop(6.0f);
}

std::wstring DisplayName(const net::AuthUser& user) {
  if (!user.username.empty()) return user.username;
  if (!user.email.empty()) {
    const auto at = user.email.find(L'@');
    return at == std::wstring::npos ? user.email : user.email.substr(0, at);
  }
  return L"Chatter user";
}

}  // namespace

void AccountPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  const auto auth = ctx.auth.Snapshot();
  if (auth.revision != lastRevision_) {
    lastRevision_ = auth.revision;
    if (!auth.busy && (auth.operation == net::AuthOperation::SignIn ||
                       auth.operation == net::AuthOperation::SignUp)) {
      if (!password_.empty()) SecureZeroMemory(password_.data(), password_.size() * sizeof(wchar_t));
      if (!confirmPassword_.empty()) SecureZeroMemory(confirmPassword_.data(), confirmPassword_.size() * sizeof(wchar_t));
      password_.clear();
      confirmPassword_.clear();
    }
    if (!auth.pendingEmail.empty()) email_ = auth.pendingEmail;
    if (auth.operation == net::AuthOperation::SignUp && auth.status == net::AuthStatus::VerificationPending)
      showSignInOverPending_ = false;
    if (auth.status == net::AuthStatus::SignedIn) {
      localError_.clear();
      showSignInOverPending_ = false;
    }
  }

  Rect area = body.inset(theme::kPagePadding);
  if (auth.status == net::AuthStatus::Unconfigured) {
    ui.SectionHeading(area.CutTop(28), L"Local profiles");
    ui.Text(area.CutTop(40), L"Sign-in isn't configured for this build. You can still create, edit and share profiles.",
            {FontRole::Body, theme::kTextDim, Align::Left, false, true});
    if (ui.Button(Hash("account.profiles"), area.CutTop(30).withW(140), L"Manage profiles", {.variant = ButtonVariant::Outline}))
      ctx.host.NavigateTo(PageId::Profiles);
    area.CutTop(24);
    ui.HLine(area.x, area.right(), area.y);
    area.CutTop(14);
    ui.SectionHeading(area.CutTop(28), L"Account setup for developers");
    ui.Text(area.CutTop(98),
            L"Run supabase/schema.sql and set the project URL and publishable key in src/net/SupabaseConfig.h. "
            L"Never include a service-role key. Enable email confirmation and configure production SMTP.\n\n"
            L"For local testing, use CHATTER_SUPABASE_URL and CHATTER_SUPABASE_PUBLISHABLE_KEY.",
            {FontRole::Small, theme::kTextDim, Align::Left, false, true});
    return;
  }

  if (auth.status == net::AuthStatus::SignedIn) {
    const float width = std::min(720.0f, area.w);
    Rect card{area.cx() - width * 0.5f, area.y + 8.0f, width, 330.0f};
    ui.HLine(card.x, card.right(), card.y + 156);
    Rect inner = card.inset(22.0f);
    ui.Text(inner.CutTop(20.0f), L"Signed in", {FontRole::Caption, theme::kTextMuted});
    ui.Text(inner.CutTop(34.0f), DisplayName(auth.user), {FontRole::Large, theme::kText});
    ui.Text(inner.CutTop(26.0f), auth.user.email, {FontRole::Body, theme::kTextDim});
    inner.CutTop(10.0f);

    Rect verified = inner.CutTop(28.0f);
    const std::wstring badge = auth.user.emailConfirmed ? L"Email verified" : L"Email not verified";
    const auto badgeBg = auth.user.emailConfirmed ? theme::kSuccessSoft : theme::kWarningSoft;
    const auto badgeFg = auth.user.emailConfirmed ? theme::kSuccess : theme::kWarning;
    ui.Badge({verified.x, verified.y + 3.0f, ui.BadgeWidth(badge) + 18.0f, 22.0f}, badge, badgeBg, badgeFg);
    inner.CutTop(14.0f);

    ui.Text(inner.CutTop(24.0f), L"Profile storage", {FontRole::BodyStrong, theme::kText});
    ui.Text(inner.CutTop(42.0f),
            L"Your profiles are stored on this device. Use Profiles to export or share them.",
            {FontRole::Small, theme::kTextDim, Align::Left, true, true});
    inner.CutTop(14.0f);

    Rect buttons = inner.CutTop(36.0f);
    Rect signOut = buttons.CutRight(116.0f);
    buttons.CutRight(10.0f);
    Rect reset = buttons.CutRight(174.0f);
    const bool ready = !auth.busy;
    if (ui.Button(Hash("account.refresh"), buttons.CutLeft(150.0f),
                  auth.busy && auth.operation == net::AuthOperation::RefreshUser ? L"Refreshing…" : L"Refresh Account",
                  Primary(ready))) {
      ctx.auth.RefreshUser();
    }
    if (ui.Button(Hash("account.reset.signedin"), reset, L"Send Password Reset", Ghost(ready))) {
      ctx.auth.SendPasswordReset(auth.user.email);
    }
    ButtonOpts signOutOpts;
    signOutOpts.variant = ButtonVariant::Danger;
    signOutOpts.enabled = ready;
    if (ui.Button(Hash("account.signout"), signOut, auth.busy ? L"Working…" : L"Sign out", signOutOpts)) {
      ctx.auth.SignOut();
    }

    if (!auth.error.empty()) {
      inner.CutTop(10.0f);
      ui.Text(inner.CutTop(38.0f), auth.error, {FontRole::Small, theme::kDanger, Align::Left, true, true});
    } else if (!auth.message.empty()) {
      inner.CutTop(10.0f);
      ui.Text(inner.CutTop(38.0f), auth.message, {FontRole::Small, theme::kSuccess, Align::Left, true, true});
    }
    return;
  }

  if (auth.status == net::AuthStatus::VerificationPending && !showSignInOverPending_) {
    const float width = std::min(620.0f, area.w);
    Rect card{area.cx() - width * 0.5f, area.y + 14.0f, width, 330.0f};
    ui.Card(Hash("account.verify"), card, false, false, &theme::kAccent);
    Rect inner = card.inset(24.0f);
    ui.Text(inner.CutTop(34.0f), L"Verify your email", {FontRole::Heading, theme::kText});
    ui.Text(inner.CutTop(58.0f),
            L"Open the verification message from Chatter/Supabase. Once the link confirms your address, return here and sign in.",
            {FontRole::Body, theme::kTextDim, Align::Left, true, true});
    inner.CutTop(8.0f);
    ui.Text(inner.CutTop(22.0f), L"Email", {FontRole::Caption, theme::kTextMuted});
    ui.Text(inner.CutTop(34.0f), auth.pendingEmail.empty() ? email_ : auth.pendingEmail,
            {FontRole::BodyStrong, theme::kText});
    inner.CutTop(12.0f);
    const bool verificationFeedback = auth.operation == net::AuthOperation::SignUp ||
                                      auth.operation == net::AuthOperation::ResendVerification;
    if (verificationFeedback && !auth.error.empty())
      ui.Text(inner.CutTop(42.0f), auth.error, {FontRole::Small, theme::kDanger, Align::Left, true, true});
    else if (verificationFeedback && !auth.message.empty())
      ui.Text(inner.CutTop(42.0f), auth.message, {FontRole::Small, theme::kSuccess, Align::Left, true, true});
    else
      inner.CutTop(42.0f);

    Rect buttons = inner.CutTop(38.0f);
    Rect back = buttons.CutRight(140.0f);
    buttons.CutRight(10.0f);
    const bool ready = !auth.busy;
    if (ui.Button(Hash("account.resend"), buttons,
                  auth.busy ? L"Requesting…" : L"Resend Verification", Primary(ready))) {
      const auto address = auth.pendingEmail.empty() ? email_ : auth.pendingEmail;
      if (!ctx.auth.ResendVerification(address)) localError_ = L"Enter a valid email address first.";
    }
    if (ui.Button(Hash("account.verify.back"), back, L"Back to Sign In", Ghost(ready))) {
      mode_ = Mode::SignIn;
      localError_.clear();
      // The auth manager deliberately stays VerificationPending so the pending email is not
      // lost. The page switches to the sign-in form locally below.
      showSignInOverPending_ = true;
    }
    return;
  }

  const float width = std::min(384.0f, area.w);
  Rect form{area.cx() - width * .5f, area.y + 20, width, area.h - 20};

  if (mode_ == Mode::ForgotPassword) {
    ui.Text(form.CutTop(32.0f), L"Reset password", {FontRole::Heading});
    ui.Text(form.CutTop(52.0f),
            L"We'll ask Supabase to send the recovery email. The final reset page uses the Auth Site URL/redirect configured for your project.",
            {FontRole::Small, theme::kTextDim, Align::Left, true, true});
    form.CutTop(10.0f);
    Field(ui, Hash("account.forgot.email"), form, L"Email", &email_, L"you@example.com", !auth.busy);
    if (!localError_.empty())
      ui.Text(form.CutTop(34.0f), localError_, {FontRole::Small, theme::kDanger, Align::Left, true, true});
    else if (auth.operation == net::AuthOperation::PasswordReset && !auth.error.empty())
      ui.Text(form.CutTop(34.0f), auth.error, {FontRole::Small, theme::kDanger, Align::Left, true, true});
    else if (auth.operation == net::AuthOperation::PasswordReset && !auth.message.empty())
      ui.Text(form.CutTop(34.0f), auth.message, {FontRole::Small, theme::kSuccess, Align::Left, true, true});
    else
      form.CutTop(34.0f);
    Rect buttons = form.CutTop(38.0f);
    Rect back = buttons.CutLeft(110.0f);
    buttons.CutLeft(10.0f);
    if (ui.Button(Hash("account.forgot.back"), back, L"Back", Ghost(!auth.busy))) {
      mode_ = Mode::SignIn;
      localError_.clear();
    }
    if (ui.Button(Hash("account.forgot.send"), buttons,
                  auth.busy ? L"Sending…" : L"Send Reset Email", Primary(!auth.busy))) {
      localError_.clear();
      if (!net::LooksLikeEmailAddress(Trim(email_))) localError_ = L"Enter a valid email address.";
      else ctx.auth.SendPasswordReset(email_);
    }
    return;
  }

  static const std::vector<std::wstring> modes{L"Sign in", L"Create account"};
  int tab = mode_ == Mode::SignIn ? 0 : 1;
  if (ui.Segmented(Hash("account.mode"), form.CutTop(34), &tab, modes, !auth.busy)) {
    mode_ = tab == 0 ? Mode::SignIn : Mode::SignUp;
    localError_.clear();
  }
  const bool signInMode = mode_ == Mode::SignIn;
  form.CutTop(12.0f);

  ui.Text(form.CutTop(30.0f), signInMode ? L"Welcome back" : L"Create your Chatter account",
          {FontRole::Heading});
  form.CutTop(4.0f);

  if (!signInMode)
    Field(ui, Hash("account.username"), form, L"Username", &username_, L"3–20 letters, numbers, or _", !auth.busy, false, 20);
  Field(ui, Hash("account.email"), form, L"Email", &email_, L"you@example.com", !auth.busy, false, 254);
  Field(ui, Hash("account.password"), form, L"Password", &password_, L"At least 8 characters", !auth.busy, true, 128);
  if (!signInMode)
    Field(ui, Hash("account.confirm"), form, L"Confirm password", &confirmPassword_, L"Repeat your password", !auth.busy, true, 128);

  const bool formFeedback = signInMode ? auth.operation == net::AuthOperation::SignIn
                                       : auth.operation == net::AuthOperation::SignUp;
  if (!localError_.empty())
    ui.Text(form.CutTop(32.0f), localError_, {FontRole::Small, theme::kDanger, Align::Left, true, true});
  else if (formFeedback && !auth.error.empty())
    ui.Text(form.CutTop(32.0f), auth.error, {FontRole::Small, theme::kDanger, Align::Left, true, true});
  else if (formFeedback && !auth.message.empty())
    ui.Text(form.CutTop(32.0f), auth.message, {FontRole::Small, theme::kSuccess, Align::Left, true, true});
  else
    form.CutTop(32.0f);

  if (signInMode) {
    Rect actions = form.CutTop(38.0f);
    Rect forgot = actions.CutLeft(150.0f);
    actions.CutLeft(10.0f);
    if (ui.Button(Hash("account.forgot"), forgot, L"Forgot password?", Ghost(!auth.busy))) {
      mode_ = Mode::ForgotPassword;
      localError_.clear();
    }
    if (ui.Button(Hash("account.signin"), actions,
                  auth.busy ? L"Signing In…" : L"Sign in", Primary(!auth.busy))) {
      localError_.clear();
      const auto email = Trim(email_);
      if (!net::LooksLikeEmailAddress(email)) localError_ = L"Enter a valid email address.";
      else if (password_.empty()) localError_ = L"Enter your password.";
      else if (!ctx.auth.SignIn(email, password_)) localError_ = L"Another account request is already running.";
    }
  } else {
    if (ui.Button(Hash("account.signup"), form.CutTop(38.0f),
                  auth.busy ? L"Creating Account…" : L"Create account", Primary(!auth.busy))) {
      localError_.clear();
      const auto username = Trim(username_);
      const auto email = Trim(email_);
      if (!net::IsValidAccountUsername(username)) localError_ = L"Username must be 3–20 characters using only letters, numbers, and _.";
      else if (!net::LooksLikeEmailAddress(email)) localError_ = L"Enter a valid email address.";
      else if (password_.size() < 8) localError_ = L"Password must be at least 8 characters.";
      else if (password_ != confirmPassword_) localError_ = L"Passwords do not match.";
      else if (!ctx.auth.SignUp(email, password_, username)) localError_ = L"Another account request is already running.";
    }
  }
}

}  // namespace chatter::ui
