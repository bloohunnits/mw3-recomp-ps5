# Fetches each source at its fixed version and applies our patches.
mkdir -p $W/src $W/dl
get() { # name, repository, revision, [patch], [submodules, by path]
  local d=$W/src/$1 patch=${4:-} key=$3; [ -z "$patch" ] || key="$3 $(sha256sum < $patch | cut -c1-16)"
  have src-$1 "$key" && return
  echo "$1"; mkdir -p $d; [ -d $d/.git ] || { git -C $d init -q; git -C $d remote add origin https://github.com/$2; }
  git -C $d cat-file -e "$3^{commit}" 2>/dev/null || run fetch-$1 git -C $d fetch --depth 1 origin $3
  git -C $d checkout -qf $3; git -C $d clean -fdq
  [ -z "${5:-}" ] || run modules-$1 git -C $d submodule update --init --depth 1 --jobs 6 $5
  [ -z "$patch" ] || git -C $d apply --whitespace=nowarn $patch
  mark src-$1 "$key"
}
file() { # address, hash
  local f=$W/dl/${1##*/}; [ -f $f ] && echo "$2  $f" | sha256sum -c --quiet 2>/dev/null && return
  echo "${1##*/}"; wget -q --tries=3 "$1" -O $f; echo "$2  $f" | sha256sum -c --quiet
}
unpack() { # name, address, hash
  file $2 $3; have src-$1 $3 && return
  echo "$1"; rm -rf $W/src/$1; mkdir -p $W/src/$1; tar xzf $W/dl/${2##*/} -C $W/src/$1 --strip 1; mark src-$1 $3
}
get PS5_Vulkan mihawk-99/PS5_Vulkan $VULKAN_REV
get PS5_PayloadSDK mihawk-99/PS5_PayloadSDK $SDK_REV
get PS5_Mesa mihawk-99/PS5_Mesa $MESA_REV
get Vulkan-Headers KhronosGroup/Vulkan-Headers $VKHEADERS_REV
get SDL libsdl-org/SDL $SDL_REV $R/src/sdl-ps5/sdl.patch
get mw3-recomp yassinsolim/mw3-recomp $RUNTIME_REV $R/patches/mw3-recomp.patch
# Our own files in it (src/port has the same folders). Only what changed is copied, so only that compiles again.
(cd $R/src/port; find . -type f | while read -r f; do cmp -s $f $X/$f || { mkdir -p $X/$(dirname $f); cp $f $X/$f; }; done)
get XenonRecomp hedge-dev/XenonRecomp $XENON_REV $X/patches/xenonrecomp-mw2.patch "thirdparty/fmt thirdparty/libmspack thirdparty/simde thirdparty/tiny-AES-c thirdparty/tomlplusplus thirdparty/xxHash"
rm -rf $X/XenonRecomp; ln -s $W/src/XenonRecomp $X/XenonRecomp
unpack ffmpeg-xma $FFMPEG_URL $FFMPEG_SHA256; unpack gsc-tool $GSC_URL $GSC_SHA256
file $LLVM_URL $LLVM_SHA256; file $ICONV_URL $ICONV_SHA256; file $ZLIB_URL $ZLIB_SHA256
