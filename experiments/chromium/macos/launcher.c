#include <mach-o/dyld.h>
#include <errno.h>
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int directory(const char *path) {
  if (mkdir(path, 0700) == 0 || errno == EEXIST) {
    struct stat info;
    return stat(path, &info) == 0 && S_ISDIR(info.st_mode);
  }
  return 0;
}

int main(void) {
  char path[PATH_MAX], executable[PATH_MAX], storage[PATH_MAX];
  char private_home[PATH_MAX], profile[PATH_MAX], pages[PATH_MAX];
  uint32_t size = sizeof(path);
  struct passwd *user = getpwuid(getuid());
  if (!user || _NSGetExecutablePath(path, &size) || !realpath(path, executable)) {
    perror("Find Eidos browser paths");
    return 1;
  }
  char *slash = strrchr(executable, '/');
  if (!slash) return 1;
  *slash = '\0';
  if (snprintf(path, sizeof(path), "%s/Aven", executable) >= (int)sizeof(path)) return 1;
  slash = strrchr(executable, '/');
  if (!slash) return 1;
  *slash = '\0';
  if (snprintf(pages, sizeof(pages), "%s/Resources/browser-pages", executable) >= (int)sizeof(pages) ||
      snprintf(storage, sizeof(storage), "%s/Library/Application Support/Eidos Browser", user->pw_dir) >= (int)sizeof(storage) ||
      snprintf(private_home, sizeof(private_home), "%s/home", storage) >= (int)sizeof(private_home) ||
      snprintf(profile, sizeof(profile), "--user-data-dir=%s/profile", storage) >= (int)sizeof(profile)) return 1;
  if (!directory(storage) || !directory(private_home)) { perror("Create Eidos browser storage"); return 1; }
  if (setenv("CFFIXED_USER_HOME", private_home, 1) || setenv("EIDOS_EXPERIMENT_PAGES", pages, 1)) {
    perror("Set private browser environment");
    return 1;
  }
  char *const arguments[] = {path, profile, "--no-first-run", NULL};
  execv(path, arguments);
  perror("Start Eidos Chromium browser");
  return 1;
}
