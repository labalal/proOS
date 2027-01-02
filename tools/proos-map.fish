function proos-map --description 'Build the current proOS code map and open it in detached Chromium'
    if test (count $argv) -gt 1
        echo 'Usage: proos-map [branch-to-compare]'
        return 2
    end

    if test (count $argv) -eq 1; and test "$argv[1]" = --help
        echo 'Usage: proos-map [branch-to-compare]'
        echo 'Builds the current working tree; an optional branch is checked for merge conflicts.'
        return 0
    end

    if not command git rev-parse --show-toplevel >/dev/null 2>&1
        echo 'proos-map: run this inside the proOS git worktree.' >&2
        return 1
    end

    if not type -q make; or not type -q doxygen; or not type -q chromium
        echo 'proos-map: make, doxygen, and chromium must be available on PATH.' >&2
        return 1
    end

    set -l repo_root (command git rev-parse --show-toplevel)
    pushd "$repo_root" >/dev/null
    if test $status -ne 0
        echo 'proos-map: could not enter the repository root.' >&2
        return 1
    end

    if not test -f Doxyfile
        popd >/dev/null
        echo "proos-map: Doxyfile not found in $repo_root." >&2
        return 1
    end

    set -l compare_branch
    if test (count $argv) -eq 1
        set compare_branch "$argv[1]"
        if not command git rev-parse --verify --quiet "$compare_branch^{commit}" >/dev/null
            popd >/dev/null
            echo "proos-map: cannot resolve branch or commit '$compare_branch'." >&2
            return 1
        end

        echo "Checking committed HEAD against '$compare_branch' (no checkout; working-tree edits are not included):"
        command git merge-tree --write-tree HEAD "$compare_branch"
        set -l merge_status $status
        if test $merge_status -eq 0
            echo 'No merge conflicts between the committed revisions.'
        else if test $merge_status -eq 1
            echo 'Merge conflicts reported above. Continuing with the current working tree.'
        else
            popd >/dev/null
            echo "proos-map: git merge-tree failed with status $merge_status." >&2
            return $merge_status
        end
    end

    set -l current_branch (command git branch --show-current)
    if test -z "$current_branch"
        set current_branch (command git rev-parse --short HEAD)
    end
    echo "Generating code map from current worktree ($current_branch)."

    command make compile-commands
    set -l command_status $status
    if test $command_status -ne 0
        popd >/dev/null
        return $command_status
    end

    command doxygen Doxyfile
    set command_status $status
    if test $command_status -ne 0
        popd >/dev/null
        return $command_status
    end

    set -l index_file "$repo_root/build/code-map/html/index.html"
    if not test -f "$index_file"
        popd >/dev/null
        echo "proos-map: Doxygen did not produce $index_file." >&2
        return 1
    end

    set -l ozone x11
    if set -q PROOS_MAP_OZONE
        set ozone "$PROOS_MAP_OZONE"
    end
    if test "$ozone" != x11; and test "$ozone" != wayland
        popd >/dev/null
        echo 'proos-map: PROOS_MAP_OZONE must be x11 or wayland.' >&2
        return 2
    end

    set -l chromium_args --new-window "--ozone-platform=$ozone"
    if test "$ozone" = wayland
        set -a chromium_args --disable-vulkan
    end
    set -l browser_log "$repo_root/build/code-map/chromium.log"
    command nohup chromium $chromium_args "file://$index_file" \
        >"$browser_log" 2>&1 </dev/null &
    set -l browser_pid $last_pid
    disown $browser_pid
    set command_status $status
    popd >/dev/null
    if test $command_status -ne 0
        echo "proos-map: Chromium launch failed; see $browser_log." >&2
        return $command_status
    end
    echo "Opened $index_file in detached Chromium (PID $browser_pid)."
    echo "Chromium output: $browser_log"
end
