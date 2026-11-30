#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#


# nlohmann_json
message(STATUS "Fetching nlohmann_json")

pesto_dep_source_args(json _json_src)
fetchcontent_declare(
    json #
    DOWNLOAD_EXTRACT_TIMESTAMP true #
    EXCLUDE_FROM_ALL
    ${_json_src}
)
fetchcontent_makeavailable(json)
