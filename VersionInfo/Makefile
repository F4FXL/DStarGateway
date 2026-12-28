SRCS = $(wildcard *.cpp)
OBJS = $(SRCS:.cpp=.o)
DEPS = $(SRCS:.cpp=.d)

VersionInfo.a: $(OBJS)
	$(AR) rcs $@ $(OBJS)

VersionInfo.o: GitVersion.h

%.o: %.cpp
	$(CC) $(CPPFLAGS) -MMD -MP -c $< -o $@

-include $(DEPS)

# Only replace the header when the revision or branch changes.
GitVersion.h: FORCE
	@set -e; \
	revision=0000000; branch='UNKNOWN BRANCH'; \
	if test -e ../.git; then \
		revision=$$(git rev-parse --short HEAD); \
		branch=$$(git branch --show-current | sed 's/"/\\"/g'); \
	fi; \
	tmp=$$(mktemp "$@.XXXXXX"); \
	trap 'rm -f "$$tmp"' EXIT; \
	printf '%s\n' '#pragma once' '#include <string>' \
		"const std::string gitversion(\"$$revision\");" \
		"const std::string gitBranch(\"$$branch\");" > "$$tmp"; \
	if ! cmp -s "$$tmp" "$@"; then \
		echo "Git version has changed"; \
		mv -f "$$tmp" "$@"; \
	fi

.PHONY: clean
clean:
	$(RM) *.o *.d VersionInfo.a GitVersion.h

.PHONY: FORCE
FORCE:
	@true
