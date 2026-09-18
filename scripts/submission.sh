#!/bin/sh

set -eu

SDK_ARCHIVE_ROOT="nRF5_SDK_17.1.0_ddde560"
SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO_ROOT=$(CDPATH= cd -- "$SCRIPT_DIR/.." && pwd)
SUBMISSIONS_DIR="$REPO_ROOT/submissions"

usage() {
    echo "Usage: $0 <lab-project-directory>" >&2
    echo "Example: $0 ee414_lab0_20210372_yeominhyeok" >&2
    exit 2
}

[ "$#" -eq 1 ] || usage

PROJECT_NAME=$1
case "$PROJECT_NAME" in
    ee414_lab[0-9]*_*) ;;
    *)
        echo "error: expected a project directory named like ee414_lab0_studentID_name" >&2
        exit 2
        ;;
esac

PROJECT_DIR="$REPO_ROOT/examples/peripheral/$PROJECT_NAME"
[ -d "$PROJECT_DIR" ] || {
    echo "error: project directory not found: $PROJECT_DIR" >&2
    exit 1
}

for required_dir in components config documentation external external_tools integration modules; do
    [ -d "$REPO_ROOT/$required_dir" ] || {
        echo "error: required SDK directory not found: $required_dir" >&2
        exit 1
    }
done

mkdir -p "$SUBMISSIONS_DIR"
STAGING_DIR=$(mktemp -d "${TMPDIR:-/tmp}/ee414-submission.XXXXXX")
trap 'rm -rf "$STAGING_DIR"' EXIT HUP INT TERM

PACKAGE_ROOT="$STAGING_DIR/$SDK_ARCHIVE_ROOT"
mkdir -p "$PACKAGE_ROOT/examples/peripheral"

copy_tree() {
    source_path=$1
    destination_path=$2
    rsync -a \
        --exclude='.DS_Store' \
        --exclude='.git/' \
        --exclude='.omx/' \
        --exclude='.codex/' \
        --exclude='.claude/' \
        --exclude='.vscode/' \
        --exclude='.idea/' \
        --exclude='Output/' \
        --exclude='_build/' \
        --exclude='*.emSession' \
        "$source_path" "$destination_path"
}

for sdk_dir in components config documentation external external_tools integration modules; do
    copy_tree "$REPO_ROOT/$sdk_dir" "$PACKAGE_ROOT/"
done
copy_tree "$PROJECT_DIR" "$PACKAGE_ROOT/examples/peripheral/"

for sdk_file in license.txt nRF_MDK_8_40_3_IAR_BSDLicense.msi; do
    if [ -f "$REPO_ROOT/$sdk_file" ]; then
        cp -p "$REPO_ROOT/$sdk_file" "$PACKAGE_ROOT/"
    fi
done

ARCHIVE_PATH="$SUBMISSIONS_DIR/$PROJECT_NAME.zip"
TEMP_ARCHIVE="$SUBMISSIONS_DIR/.$PROJECT_NAME.zip.tmp"
rm -f "$TEMP_ARCHIVE"

ditto -c -k --keepParent --norsrc --noextattr "$PACKAGE_ROOT" "$TEMP_ARCHIVE"
mv -f "$TEMP_ARCHIVE" "$ARCHIVE_PATH"

echo "Created: $ARCHIVE_PATH"
echo "Archive root: $SDK_ARCHIVE_ROOT/"
