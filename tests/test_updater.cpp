// Exercise the production parser and source selection without making network requests.
#include "../ui/ui_updater.cpp"
using namespace octans_ui;

static const char sha[] = "1234567890abcdef1234567890abcdef1234567890abcdef1234567890abcdef";
static char replies[4][2048];
static int queries;
static bool Fetch(WinHttpApi &, const wchar_t *url, char *buf, size_t cap, size_t *) {
    int i = url == kUrlAtomGitApi ? 0 : url == kUrlGithubApi ? 1 : url == kUrlManifestCn ? 2 : 3;
    ++queries;
    if (!replies[i][0]) return false;
    snprintf(buf, cap, "%s", replies[i]);
    return true;
}

static void Reply(int i, const char *version, const char *digest = sha) {
    char url[256];
    const char *repo = i % 2 ? "github.com/s0ng1v" : "atomgit.com/gcw_dkdsv0bD";
    snprintf(url, sizeof(url), "https://%s/Octans/releases/download/v%s/Octans-Setup-v%s.exe", repo, version, version);
    if (i < 2) {
        const char *fmt = i ?
            R"({"tag_name":"v%s","assets":[{"uploader":{"test":"}"},"digest":"sha256:%s","browser_download_url":"%s"}]})" :
            R"({"tag_name":"v%s","assets":[{"browser_download_url":"%s","digest":"sha256:%s"}]})";
        snprintf(replies[i], sizeof(replies[i]), fmt, version, i ? digest : url, i ? url : digest);
    } else {
        snprintf(replies[i], sizeof(replies[i]), R"({"version":"%s","download_%s":"%s","sha256":"%s"})",
                 version, i == 2 ? "cn" : "global", url, digest);
    }
}

static int checks;
#define CHECK(cond) do { ++checks; if (!(cond)) { printf("Updater test failed at %d\n", __LINE__); return 1; } } while (0)
int main() {
    WinHttpApi api;
    UpdateInfo info;
    volatile LONG cancel = 0;
    auto resolve = [&](bool manual = true) {
        info = {};
        queries = 0;
        return ResolveUpdates(api, &info, manual, &cancel, Fetch);
    };
    Reply(0, "9.1.9");
    Reply(1, "9.1.10");
    CHECK(resolve(false) && queries == 1 && info.used_cn_mirror);
    UpdateInfo cached = info;
    CHECK(resolve() && queries == 2 && !info.used_cn_mirror && !strcmp(info.latest_version, "9.1.10"));
    CHECK(ConfirmUpdate(cached, &info));
    CHECK(!ConfirmUpdate(info, &cached));
    Reply(0, "9.2.1");
    CHECK(resolve() && info.used_cn_mirror && !strcmp(info.latest_version, "9.2.1"));
    cached = info;
    CHECK(ConfirmUpdate(cached, &info));
    info.sha256[0] = 'f';
    CHECK(!ConfirmUpdate(cached, &info));
    Reply(1, "9.2.1", info.sha256);
    CHECK(!resolve() && !info.has_update && *info.error_msg);
    Reply(1, "9.2.2", "invalid");
    CHECK(!resolve());
    Reply(3, "9.2.2");
    CHECK(resolve() && !info.used_cn_mirror && queries == 3);
    replies[0][0] = replies[1][0] = 0;
    Reply(2, "10.0.0");
    CHECK(resolve() && queries == 4 && info.used_cn_mirror);
    replies[3][0] = 0;
    *strstr(replies[2], "atomgit") = 'x';
    CHECK(!resolve());
    Reply(2, "9.2.2-beta");
    CHECK(!resolve());
    Reply(2, "9.2.2", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaag");
    CHECK(!resolve());
    replies[2][0] = 0;
    Reply(0, "9.1.9");
    char *digest = strstr(replies[0], "\"digest\"");
    snprintf(digest, 200, R"("empty":0},{"digest":"sha256:%s"}]})", sha);
    CHECK(!resolve());
    Reply(0, "9.1.9");
    strcpy(strstr(replies[0], "]}"), "],\"prerelease\":true}");
    CHECK(!resolve());
    Reply(0, "1.0.0");
    CHECK(!resolve() && *info.error_msg);
    Reply(0, OCTANS_VERSION_STR);
    CHECK(resolve() && !info.has_update);
    cancel = 1;
    CHECK(!resolve() && !queries);
    printf("Updater: %d checks passed\n", checks);
    return 0;
}
