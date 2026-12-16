#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
set -euo pipefail
cmake=$1 build=$2 host=$3 expected=$4 config=${5:-} cpack=${6:-}
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
prefix="$tmp/installed frontend"
"$cmake" --install "$build" --prefix "$prefix" ${config:+--config "$config"}
driver="$prefix/bin/ptoc"
example="$prefix/share/pto/vector.cpp"
CLANG="$host" "$driver" "$example" > "$tmp/vector.pto"
diff -u "$prefix/share/pto/expected.pto" "$tmp/vector.pto"

# A rejected compiler must never receive -load, even when selected via PATH.
export MARKER="$tmp/loaded"
fake="$tmp/clang++-${expected%%.*}"
cat > "$fake" <<'EOF'
#!/usr/bin/env bash
if [[ $# == 1 && $1 == --version ]]; then
  echo "Ubuntu clang version $FAKE_VERSION"
  exit 0
fi
touch "$MARKER"
exit 1
EOF
chmod +x "$fake"
reject() {
  if "$driver" "$example" > "$tmp/out" 2> "$tmp/err"; then
    echo 'ptoc accepted an incompatible host' >&2
    exit 1
  fi
  grep -F "expected Clang $expected" "$tmp/err"
  [[ ! -e $MARKER && ! -s $tmp/out ]]
}
CLANG="$fake" FAKE_VERSION="${expected%.*}.$((${expected##*.} + 1))" reject
CLANG='' PATH="$tmp:$PATH" FAKE_VERSION="$((${expected%%.*} + 1)).0.0" reject
CLANG="$fake" FAKE_VERSION=unknown reject

# Build and unpack the actual archive, not just cmake --install.
package="$tmp/package"
mkdir "$package"
(cd "$build" && "$cpack" --config CPackConfig.cmake -B "$tmp/fresh" >/dev/null)
archives=("$tmp/fresh"/pto-frontend-*.tar.gz)
[[ ${#archives[@]} == 1 && -f ${archives[0]} ]]
tar xzf "${archives[0]}" -C "$package"
test -x "$package/bin/ptoc"
test -f "$package/lib/PTO.so"
CLANG="$host" "$package/bin/ptoc" "$package/share/pto/vector.cpp" > "$tmp/package.pto"
diff -u "$package/share/pto/expected.pto" "$tmp/package.pto"
