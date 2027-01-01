# Checks MGED's graphics window with the display manager named by DM.
#
# Run as   mged --rcfile mged_togl.tcl -C -a $DM model.g
# with OUT set to a folder for the results and SHOW to an object to draw.
# Results go to $OUT/result.txt.  Marker files named step-NAME tell the
# script that started MGED when to look at the desktop or the CPU time.

set check_failed 0
set check_log [open $env(OUT)/result.txt w]
fconfigure $check_log -buffering line

proc note {text} { puts $::check_log "INFO $text" }

proc check {ok text} {
    puts $::check_log "[expr {$ok ? {PASS} : {FAIL}}] $text"
    if {!$ok} { set ::check_failed 1 }
}

proc pause {ms} {
    after $ms {set ::pause_done 1}
    vwait ::pause_done
}

proc step {name ms} {
    close [open $::env(OUT)/step-$name w]
    pause $ms
}

# Look at a grid of points and find the background color, how many points
# differ from it, and the middle and height of the drawn part, both as a
# percentage of the picture's height.
proc picture_stats {file} {
    set picture [image create photo -file $file]
    set width [image width $picture]
    set height [image height $picture]
    set background [$picture get 2 2]
    set drawn 0
    set top $height
    set bottom 0
    for {set y 2} {$y < $height} {incr y 3} {
	for {set x 2} {$x < $width} {incr x 3} {
	    if {[$picture get $x $y] eq $background} continue
	    incr drawn
	    if {$y < $top} { set top $y }
	    if {$y > $bottom} { set bottom $y }
	}
    }
    image delete $picture
    return [list $width $height $background $drawn \
	[expr {50 * ($top + $bottom) / $height}] [expr {100 * ($bottom - $top) / $height}]]
}

proc check_picture {name window {color "0 0 50"}} {
    winset $window
    set file $::env(OUT)/$name.png
    if {[catch {screengrab $file} message] || ![file exists $file]} {
	check 0 "$name: screengrab: $message"
	return
    }
    if {[catch {picture_stats $file} stats]} {
	check 0 "$name: reading the picture: $stats"
	return
    }
    lassign $stats width height background drawn middle tall
    note "$name: ${width}x$height, background $background, $drawn points drawn, middle $middle%, height $tall%"
    # Some screens have more pixels than Tk's units.
    set tk_width [winfo width $window]
    set tk_height [winfo height $window]
    set scale [expr {round(double($width) / $tk_width)}]
    check [expr {$width == $scale * $tk_width && $height == $scale * $tk_height}] \
	"$name: picture has the window's size, ${tk_width}x$tk_height"
    check [expr {$background eq $color}] "$name: picture has the background color $color"
    # The model was fitted to the view, so it stays centered at any size and
    # keeps clear of the edges.  The side views are lower than the others.
    check [expr {$drawn > 500 && abs($middle - 50) <= 10 && $tall >= 20 && $tall <= 90}] \
	"$name: picture shows the whole model"
}

proc run_checks {} {
    global env mged_players mged_gui
    set id [lindex $mged_players 0]

    mged_layout_set_mode $id combined
    # Leave most of a small screen to the graphics.
    $mged_gui($id,cmd_text) configure -height 4
    pause 500
    set window $mged_gui($id,active_dm)
    set top [winfo toplevel $window]
    winset $window
    set type [string trim [dm type]]
    note "display manager $type, Tk $::tk_patchLevel, $window in $top"
    check [expr {$type eq $env(DM)}] "MGED uses $env(DM)"

    wm geometry $top 800x640+10+10
    raise $top
    pause 1500
    draw $env(SHOW)
    ae 35 25
    autoview
    refresh
    step first 2000
    check_picture first $window

    wm geometry $top 960x700+10+10
    step grown 2000
    check_picture grown $window

    wm geometry $top 700x560+10+10
    step shrunk 2000
    check_picture shrunk $window

    # A window that redraws itself endlessly uses the CPU while idle.
    step idle 5000
    step idle_end 500

    set mged_gui($id,multi_pane) 1
    setmv $id
    pause 1000
    wm geometry $top 900x720+10+10
    step panes 2000
    set count 0
    foreach corner {ul ur ll lr} {
	set pane $mged_gui($id,top).$corner
	if {![winfo exists $pane] || ![winfo ismapped $pane]} continue
	incr count
	# MGED draws only the active pane on dark blue.
	check_picture pane_$corner $pane [expr {$pane eq $window ? "0 0 50" : "0 0 0"}]
    }
    check [expr {$count == 4}] "four panes are shown"

    wm iconify $top
    pause 1000
    wm deiconify $top
    raise $top
    step restored 2000
    check_picture restored $window
}

proc wait_for_mged {tries} {
    global mged_players mged_gui
    if {[info exists mged_players] && [llength $mged_players]} {
	set id [lindex $mged_players 0]
	if {[info exists mged_gui($id,active_dm)] && [winfo exists $mged_gui($id,active_dm)]
	    && [winfo ismapped $mged_gui($id,active_dm)]} {
	    if {[catch run_checks message]} {
		check 0 "script error: $message"
		note $::errorInfo
	    }
	    finish
	    return
	}
    }
    if {$tries == 0} {
	check 0 "MGED's window did not open"
	finish
	return
    }
    after 500 [list wait_for_mged [expr {$tries - 1}]]
}

proc finish {} {
    puts $::check_log "RESULT [expr {$::check_failed ? {failed} : {passed}}]"
    close $::check_log
    close [open $::env(OUT)/step-done w]
    exit
}

after 3000 {wait_for_mged 100}
