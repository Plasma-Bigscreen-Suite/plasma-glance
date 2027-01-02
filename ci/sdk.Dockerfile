# The release build's tools, prepared: ubuntu:24.04 (the digest ci.yml pins) after ci/setup-sdk.sh.
# Nothing is listed here: what is installed is what that file installs, and it leaves the hash of
# itself in the image, so a job can tell an image of another revision from its own.
#   docker build -f ci/sdk.Dockerfile ci
FROM ubuntu:24.04@sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391
COPY setup-sdk.sh sdk.txt /opt/ci-sdk/
# What the checkout needs, as the jobs' first step installs it; then no package lists or pip cache.
RUN apt-get update \
    && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends ca-certificates git python3 \
    && sh /opt/ci-sdk/setup-sdk.sh \
    && rm -rf /var/lib/apt/lists/* /root/.cache /tmp/xdg-runtime
