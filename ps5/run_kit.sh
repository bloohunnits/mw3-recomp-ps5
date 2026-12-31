#!/bin/bash
# Runs a command in the PS5 build container. Everything built lives in the docker volume "mw3"; the Mac's files are read only.
export DOCKER_HOST=unix://$HOME/.colima/ps5/docker.sock
exec docker run --rm -i --cpus 4 -v $HOME/dev/ps5:/ps5:ro -v ps5deps:/deps:ro -v mw3:/b -v p8-cleantest:/w:ro -w /b ps5port "$@"
