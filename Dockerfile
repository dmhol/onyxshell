FROM devkitpro/devkita64:latest

RUN apt-get update \
 && apt-get install -y --no-install-recommends ccache texinfo \
 && rm -rf /var/lib/apt/lists/*

RUN dkp-pacman -Syu --noconfirm --needed switch-ntfs-3g \
 && dkp-pacman -Scc --noconfirm

RUN git clone --depth 1 --recurse-submodules https://github.com/switchbrew/libnx.git /tmp/libnx \
 && make -C /tmp/libnx install -j$(nproc) \
 && rm -rf /tmp/libnx

ENV CMAKE_GENERATOR=Ninja \
    CMAKE_C_COMPILER_LAUNCHER=ccache \
    CMAKE_CXX_COMPILER_LAUNCHER=ccache \
    CCACHE_DIR=/ccache \
    CCACHE_MAXSIZE=5G \
    CCACHE_BASEDIR=/src \
    CCACHE_COMPILERCHECK=content \
    HOME=/tmp
