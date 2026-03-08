#!/usr/bin/env bash
set -e

APP="WaveDL"

print_help() {
    echo "$APP build script"
    echo ""
    echo "Usage:"
    echo "  ./auto.sh build     Build the program"
    echo "  ./auto.sh run       Build and run"
    echo "  ./auto.sh clean     Clean build files"
    echo "  ./auto.sh rebuild   Clean and build again"
}

case "$1" in
    build)
        echo "[WaveDL] Building..."
        make
        ;;

    run)
        echo "[WaveDL] Building and running..."
        make
        make run
        ;;

    clean)
        echo "[WaveDL] Cleaning..."
        make clean
        ;;

    rebuild)
        echo "[WaveDL] Rebuilding..."
        make clean
        make
        ;;

    "" )
        echo "[WaveDL] Default: build + run"
        make
        make run
        ;;

    *)
        print_help
        ;;
esac