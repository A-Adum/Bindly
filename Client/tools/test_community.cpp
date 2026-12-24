#include "net/Community.h"

#include <cassert>
#include <string>

#include "core/Json.h"

namespace {
using namespace chatter::net::community;

void CatalogReplies() {
  auto catalog = ParseReply(Reply::Catalog, 200, R"([
    {"id":4294967298,"kind":"skin","title":"Blue \u2605","downloads":5000000000},
    {"id":2,"kind":"pack","title":"My pack"}
  ])");
  assert(catalog.error.empty() && catalog.items.size() == 2);
  const auto& skin = catalog.items.front();
  assert(skin.skin && skin.id == 4294967298 && skin.title == L"Blue \u2605" && skin.downloads == 5000000000);
  const auto& pack = catalog.items.back();
  assert(!pack.skin && pack.id == 2 && pack.downloads == 0);
  assert(ParseReply(Reply::Catalog, 200, "[]").error.empty());
  assert(!ParseReply(Reply::Catalog, 200, "{}").error.empty());
  assert(!ParseReply(Reply::Catalog, 302, "[]").error.empty());

  // A corrupt row must not replace a good catalog with a partial result.
  for (const char* row : {
      R"({"id":1,"kind":"skin","title":"Duplicate ID"})",
      R"({"id":2,"kind":"skin","title":"x","downloads":-1})",
      R"({"id":2,"kind":"skin","title":"x","downloads":1.5})",
      R"({"id":2,"kind":"skin","title":"x","downloads":null})",
      R"({"id":2,"kind":"skin","title":"x","downloads":9007199254740992})",
      R"({"id":2,"kind":"other","title":"x"})",
      R"({"id":2,"kind":"pack","title":"\u00a0 "})",
      R"({"id":2,"kind":"pack","title":"x\u0000y"})",
      R"({"id":2,"kind":"pack","title":"x\u202ey"})",
      R"({"id":2,"kind":"pack","title":"x","url":"https://example.com"})",
      R"({"id":"2","kind":"pack","title":"x"})",
      R"({"id":2.5,"kind":"pack","title":"x"})",
      R"({"id":0,"kind":"pack","title":"x"})",
      R"({"id":1000000000000000,"kind":"pack","title":"x"})"}) {
    const auto reply = ParseReply(Reply::Catalog, 200,
        std::string(R"([{"id":1,"kind":"pack","title":"Good"},)") + row + "]");
    assert(!reply.error.empty() && reply.items.empty());
  }
}

void Sessions() {
  constexpr auto login = R"({"user":{"email":"me@example.com"}})";
  constexpr auto header = L"__Host-bindly=a_b-C123; Max-Age=604800; Path=/; HttpOnly; Secure; SameSite=Lax";
  auto verified = ParseReply(Reply::Verification, 200, login, header);
  assert(verified.error.empty() && verified.cookie == "a_b-C123" && verified.bytes.empty());
  for (const auto* invalid : {L"", L"other=x; Secure; Path=/", L"__Host-bindly=; Secure; Path=/",
                              L"__Host-bindly=x; Path=/", L"__Host-bindly=x; Secure; Path=/api/",
                              L"__Host-bindly=x; Domain=bindly.org; Secure; Path=/",
                              L"__Host-bindly=x\r\nBad: y; Secure; Path=/"}) {
    const auto result = ParseReply(Reply::Verification, 200, login, invalid);
    assert(!result.error.empty() && result.cookie.empty());
  }
  const auto denied = ParseReply(Reply::Verification, 400, R"({"error":"Expired code."})", header);
  assert(!denied.error.empty() && !denied.expired && denied.cookie.empty());
  const auto malformed = ParseReply(Reply::Verification, 200, R"({"user":null})", header);
  assert(!malformed.error.empty() && malformed.cookie.empty());
  const auto expired = ParseReply(Reply::Submission, 401, "not JSON", header);
  assert(expired.expired && !expired.error.empty() && expired.cookie.empty());
  const auto confirmed = ParseReply(Reply::Confirmation, 200, R"({"ok":true})", header);
  assert(confirmed.error.empty() && confirmed.cookie.empty());
  assert(!ParseReply(Reply::Confirmation, 200, R"({"ok":"true"})").error.empty());
}

void Submissions() {
  const std::string pack = "{\n\"name\":\"Caf\xc3\xa9\"\n}";
  const auto upload = chatter::json::parse(EncodeSubmission(L"A \"title\"", false, pack));
  assert(upload[L"title"].asString() == L"A \"title\"");
  assert(upload[L"filename"].asString() == L"bindly.chatterpack.json");
  assert(upload[L"content"].asString() == L"{\n\"name\":\"Caf\u00e9\"\n}");
  assert(EncodeSubmission(L"Bad UTF-8", false, "\xff").empty());
  const std::string png("\x89PNG\r\n\x1a\n\0\xff", 10);
  const auto skin = chatter::json::parse(EncodeSubmission(L"Skin\\name", true, png));
  assert(skin[L"title"].asString() == L"Skin\\name" && !skin.has(L"filename"));
  assert(skin[L"content"].asString() == L"iVBORw0KGgoA/w==");
  assert(ParseReply(Reply::Skin, 200, png).bytes == png);
  assert(!ParseReply(Reply::Skin, 200, pack).error.empty());
  const auto oversized = ParseReply(Reply::Pack, 200, std::string(256 * 1024 + 1, 'x'));
  assert(!oversized.error.empty() && oversized.bytes.empty());
  const auto submission = ParseReply(Reply::Submission, 200, R"({"pack":{"id":12345678901}})");
  assert(submission.error.empty() && submission.id == 12345678901);
  assert(!ParseReply(Reply::Submission, 200, R"({"pack":{"id":2.5}})").error.empty());
}
}  // namespace

int main() {
  CatalogReplies();
  Sessions();
  Submissions();
}
