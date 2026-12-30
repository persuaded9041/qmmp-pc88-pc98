# syntax=docker/dockerfile:1
ARG BASE_IMAGE=ubuntu:26.10
FROM ${BASE_IMAGE} AS build
ARG BUILD_JOBS=2
ARG QMMP_MODE=upstream
WORKDIR /project
COPY scripts/build-container.sh /usr/local/bin/build-container
RUN bash /usr/local/bin/build-container dependencies "${QMMP_MODE}" "${BUILD_JOBS}"
COPY CMakeLists.txt COPYING README.md install.sh ./
COPY common/ common/
COPY plugins/ plugins/
COPY tests/ tests/
COPY vendor/ vendor/
RUN bash /usr/local/bin/build-container build "${BUILD_JOBS}"
FROM scratch AS artifacts
COPY --from=build /artifacts/ /
