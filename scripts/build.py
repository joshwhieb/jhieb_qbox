#!/bin/env python
# ******************************************************************************
# Copyright 2019-2024 Micron Technology, Inc. All Rights Reserved.
# This software contains confidential information and trade secrets of
# Micron Technology, Inc. Use, disclosure, or reproduction is prohibited
# without the prior express written permission of Micron Technology, Inc.
# ******************************************************************************
"""build the model"""
# standard library imports
import argparse
import multiprocessing
import os
import sys
import subprocess
from pathlib import PurePath
import time


def get_params():
    """gets the cli paramters and returns them as a dict"""
    parser = argparse.ArgumentParser()
    parser.add_argument("--no_delete", action="store_true", default=False)
    parser.add_argument("--skip_cmake", action="store_true", default=False)
    parser.add_argument('--build_type', type=str, help="release or debug", default="release")
    parser.add_argument('--core_count', type=int, help="How many cores to use for compiling.  If default then use all cores", default=-1)
    args = parser.parse_args()
    arg_dict = vars(args)
    return arg_dict


def main():
    """main"""
    params = params = get_params()
    build_type = params["build_type"]
    no_delete = params['no_delete']
    core_count = params['core_count']
    skip_cmake = params['skip_cmake']

    start_time = time.time()
    build_type = build_type.lower()
    assert build_type in ("debug", "release")

    build_folder = {
        "release": "build/release",
        "debug": "build/debug"
    }[build_type]
    failed = False

    try:
        if no_delete is False:
            cmd = f"rm -fR {build_folder:s}"
            subprocess.run(cmd, shell=True, check=True)

        cmd = f"mkdir -p {build_folder}"
        subprocess.run(cmd, shell=True, check=True)

        if not skip_cmake:
            cmake_build_cmd = (
                f"cd {build_folder} && "
                f"cmake ../.. --log-level=VERBOSE -DLIBQEMU_TARGETS=aarch64 -DCMAKE_BUILD_TYPE={build_type} 2>&1 | tee build_cmake.log"
            )
            subprocess.run(cmake_build_cmd, shell=True, check=True)
        cores = multiprocessing.cpu_count()
        if core_count > 0:
            cores = core_count
        # Can run with -d to get a ton of detail on the build.
        make_build_cmd = (
            f"cd {build_folder} && make -j {cores} VERBOSE=1 2>&1 | tee build_make.log"
        )
        subprocess.run(make_build_cmd, shell=True, check=True)
    except RuntimeError as exc:
        print(exc)
        failed = True

    elapsed_time = time.time() - start_time
    task_name = f"build_{build_type}"
    print(f"Time Elapsed: {elapsed_time}")
    if failed is True:
        sys.exit(-1)


if __name__ == "__main__":
    main()
