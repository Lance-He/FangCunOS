# Git Bash 里 /usr/bin/link 会盖住 MSVC 的 link.exe。用法：source tools/winpath.sh; wcargo test
_winpath() { echo "$PATH" | tr ':' '\n' | grep -vE '^(/usr/bin|/bin|/usr/local/bin|/mingw64/bin)$' | paste -sd: -; }
wcargo() { PATH="$(_winpath)" cargo "$@"; }
wnpm() { PATH="$(_winpath)" npm.cmd "$@"; }
