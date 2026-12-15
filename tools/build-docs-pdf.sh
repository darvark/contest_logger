#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: bash tools/build-docs-pdf.sh [options] [markdown-files...]

Convert Markdown documentation to PDF using Pandoc.

  -i, --input-dir PATH      Directory with Markdown files (default: docs)
  -o, --output-dir PATH     PDF output directory (default: build/docs-pdf)
      --combined FILE       Name of a combined PDF (default: documentation.pdf)
      --no-combined         Generate only separate PDF files
      --pdf-engine ENGINE   Pandoc PDF engine (default: xelatex/lualatex/pdflatex)
  -h, --help                Show this help

Examples:
  bash tools/build-docs-pdf.sh
  bash tools/build-docs-pdf.sh --combined contest-logger.pdf
  bash tools/build-docs-pdf.sh docs/Instrukcja_obslugi.md README.md
EOF
}

die() {
    printf 'Error: %s\n' "$*" >&2
    exit 1
}

repo_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
input_dir="$repo_dir/docs"
output_dir="$repo_dir/build/docs-pdf"
combined_name=documentation.pdf
create_combined=1
pdf_engine=
input_files=()

while (($#)); do
    case "$1" in
        -i|--input-dir|-o|--output-dir|--combined|--pdf-engine)
            (($# >= 2)) && [[ -n $2 && $2 != --* ]] ||
                die "Missing value for $1"
            case "$1" in
                -i|--input-dir) input_dir=$2 ;;
                -o|--output-dir) output_dir=$2 ;;
                --combined) combined_name=$2 ;;
                --pdf-engine) pdf_engine=$2 ;;
            esac
            shift 2
            ;;
        --no-combined)
            create_combined=0
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        -*)
            die "Unknown option: $1 (see --help)"
            ;;
        *)
            input_files+=("$1")
            shift
            ;;
    esac
done

command -v pandoc >/dev/null 2>&1 ||
    die "Missing tool: pandoc. Install it with: sudo apt install pandoc texlive-xetex"

if [[ -z $pdf_engine ]]; then
    for candidate in xelatex lualatex pdflatex; do
        if command -v "$candidate" >/dev/null 2>&1; then
            pdf_engine=$candidate
            break
        fi
    done
    [[ -n $pdf_engine ]] ||
        die "Missing PDF engine. Install a LaTeX engine, for example: sudo apt install texlive-xetex"
fi

if [[ ${#input_files[@]} -eq 0 ]]; then
    [[ -d $input_dir ]] || die "Input directory does not exist: $input_dir"
    while IFS= read -r -d '' file; do
        input_files+=("$file")
    done < <(find "$input_dir" -maxdepth 1 -type f -name '*.md' -print0 | sort -z)
else
    resolved_files=()
    for file in "${input_files[@]}"; do
        [[ -f $file ]] || die "Markdown file does not exist: $file"
        resolved_files+=("$(cd -- "$(dirname -- "$file")" && pwd)/$(basename -- "$file")")
    done
    input_files=("${resolved_files[@]}")
fi

((${#input_files[@]} > 0)) || die "No Markdown files found"
mkdir -p -- "$output_dir"
output_dir=$(cd -- "$output_dir" && pwd)

printf 'Converting %d Markdown file(s) to PDF...\n' "${#input_files[@]}"
for file in "${input_files[@]}"; do
    source_dir=$(cd -- "$(dirname -- "$file")" && pwd)
    name=$(basename -- "$file")
    name=${name%.md}.pdf
    printf '  %s -> %s\n' "$(realpath --relative-to="$repo_dir" "$file")" "$name"
    pandoc "$file" \
        --from=markdown+smart \
        --standalone \
        --toc \
        --number-sections \
        --resource-path="$source_dir:$repo_dir" \
        --pdf-engine="$pdf_engine" \
        --output="$output_dir/$name"
done

if ((create_combined)); then
    combined_temp=$(mktemp "$repo_dir/build/docs-combined.XXXXXX.md")
    trap 'rm -f -- "$combined_temp"' EXIT

    {
        printf '%s\n' '% Contest Logger - Dokumentacja'
        printf '%s\n\n' '%'
        for file in "${input_files[@]}"; do
            printf '\n\\newpage\n\n'
            cat -- "$file"
            printf '\n'
        done
    } > "$combined_temp"

    combined_output="$output_dir/$combined_name"
    printf '  combined -> %s\n' "$combined_name"
    pandoc "$combined_temp" \
        --from=markdown+smart \
        --standalone \
        --toc \
        --number-sections \
        --resource-path="$repo_dir/docs:$repo_dir" \
        --pdf-engine="$pdf_engine" \
        --output="$combined_output"
fi

printf 'PDF files saved in: %s\n' "$output_dir"
