// What two players see of each other, and the last one standing (survival_team.h).
#include "survival_team.h"
#include "title.h"

#if defined(MW3_TITLE)
std::string survival_team::Main(int last)
{
    return last ? "    precachestring( &\"PORT_TEAM_OUT\" );\n    precachestring( &\"PORT_TEAM_LAST\" );\n" : "";
}

std::string survival_team::Begin(int last, const Sees& host, const Sees& guest)
{
    std::string text;
    const auto sees = [&](int player, const Sees& s) {
        if (!s.health && !s.money) return;
        const std::string n = std::to_string(player);
        text += "    if ( level.players.size > " + n + " )\n        level.players[" + n + "] thread team_sees( " + std::to_string(s.health) + ", " + (s.money ? "1" : "0") + " );\n";
    };
    sees(0, host);
    sees(1, guest);
    if (last)
        text += "    if ( maps\\_utility::is_coop() )\n    {\n        level thread team_waves();\n\n        foreach ( one in level.players )\n            one thread team_last( " + std::to_string(last) + " );\n    }\n";
    return text;
}

// The looks are the title's own: the teammate as its challenges are, a name, a thin bar and the money beside it, above them; the
// player's own bar under the armour's shield.
std::string survival_team::Functions()
{
    return R"(
team_words( x, y, size, side )
{
    one = newclienthudelem( self );
    one.x = x;
    one.y = y;
    one.alignx = "left";
    one.aligny = "middle";
    one.horzalign = side;
    one.vertalign = "bottom_adjustable";

    // The armour's shield does not move with the screen's margins, nor does what is under it.
    if ( side == "center" )
        one.vertalign = "middle";

    one.font = "hudsmall";
    one.fontscale = size;
    one.foreground = 1;
    one.hidewheninmenu = 1;
    one.hidewhendead = 1;
    one.archived = 0;
    one.sort = 3;
    one.color = ( 1, 1, 1 );
    one.alpha = 0.85;
    self.team_parts[self.team_parts.size] = one;
    return one;
}

team_bar( x, y, wide, high, side )
{
    bar = spawnstruct();
    bar.wide = wide;
    bar.high = high;
    bar.shown = -1;
    bar.back = self team_words( x, y, 1, side );
    bar.back setshader( "black", wide + 2, high + 2 );
    bar.back.alpha = 0.5;
    bar.back.sort = 1;
    bar.fill = self team_words( x + 1, y, 1, side );
    bar.fill setshader( "white", wide, high );
    bar.fill.sort = 2;
    return bar;
}

team_bar_set( bar, part, color )
{
    now = int( bar.wide * part + 0.5 );

    if ( part > 0 && now < 1 )
        now = 1;

    bar.fill.color = color;

    if ( now == bar.shown )
        return;

    bar.shown = now;

    if ( now < 1 )
    {
        bar.fill.alpha = 0;
        return;
    }

    bar.fill.alpha = 0.85;
    bar.fill setshader( "white", now, bar.high );
}

team_health( one )
{
    if ( maps\_utility::is_player_down( one ) || one.health <= 0 )
        return 0;

    return min( 1, one.health / max( 1, one.maxhealth ) );
}

team_color( part )
{
    if ( part < 0.35 )
        return ( 1, 0.25, 0.2 );

    return ( 1, 1, 1 );
}

team_sees( health, money )
{
    self endon( "death" );
    level endon( "special_op_terminated" );
    self.team_parts = [];
    self thread team_sees_end();
    mate = undefined;
    own = undefined;
    his = undefined;
    plate = undefined;
    name = undefined;
    sign = undefined;
    sum = undefined;
    had = -1;
    state = "";

    if ( maps\_utility::is_coop() )
        mate = maps\_utility::get_other_player( self );

    if ( health )
        own = self team_bar( -50, 219, 100, 3, "center" );

    if ( isdefined( mate ) && ( health > 1 || money ) )
    {
        name = self team_words( 2, -105, 0.6, "left_adjustable" );
        name settext( mate.playername );

        if ( health > 1 )
        {
            his = self team_bar( 2, -95, 62, 4, "left_adjustable" );
            plate = self team_bar( 2, -89, 62, 2, "left_adjustable" );
        }

        if ( money )
        {
            x = 2;

            if ( health > 1 )
                x = 70;

            sign = self team_words( x, -95, 0.6, "left_adjustable" );
            sign settext( "$" );
            sum = self team_words( x + 10, -95, 0.6, "left_adjustable" );
        }
    }

    for (;;)
    {
        if ( isdefined( own ) )
        {
            part = team_health( self );
            team_bar_set( own, part, team_color( part ) );
        }

        if ( isdefined( his ) )
        {
            part = team_health( mate );
            team_bar_set( his, part, team_color( part ) );
            points = 0;

            if ( isdefined( mate.armor ) && isdefined( mate.armor["points"] ) )
                points = mate.armor["points"];

            if ( !isdefined( mate.team_plate ) || points > mate.team_plate || points <= 0 )
                mate.team_plate = max( 250, points );

            team_bar_set( plate, min( 1, points / mate.team_plate ), ( 1, 0.8, 0.3 ) );
        }

        if ( isdefined( name ) )
        {
            now = "up";

            if ( maps\_utility::is_player_down( mate ) )
                now = "down";

            if ( now != state )
            {
                state = now;
                name.color = ( 1, 1, 1 );

                if ( now == "down" )
                    name.color = ( 1, 0.25, 0.2 );
            }
        }

        if ( isdefined( sum ) && isdefined( mate.survival_credit ) && mate.survival_credit != had )
        {
            had = mate.survival_credit;
            sum setvalue( had );
        }

        wait 0.05;
    }
}

team_sees_end()
{
    level waittill( "special_op_terminated" );

    foreach ( one in self.team_parts )
    {
        if ( isdefined( one ) )
            one destroy();
    }
}

team_waves()
{
    level endon( "special_op_terminated" );
    level.team_wave = 0;

    for (;;)
    {
        level waittill( "wave_ended" );
        level.team_wave++;
    }
}

// Where this player has stood, for the other to come back to: never where they are now.
team_steps()
{
    self endon( "death" );

    for (;;)
    {
        wait 0.25;

        if ( !self isonground() || maps\_utility::is_player_down( self ) )
            continue;

        // Put somewhere else, as at the start, where they look down from the sky: nothing before counts.
        if ( !isdefined( self.team_at ) || distance( self.origin, self.team_at ) > 400 )
        {
            self.team_at = self.origin;
            self.team_before = undefined;
            continue;
        }

        if ( distance( self.origin, self.team_at ) < 70 )
            continue;

        self.team_before = self.team_at;
        self.team_at = self.origin;
    }
}

// Where the mate has been; with no such place, where this player was last on their feet.
team_back( mate )
{
    if ( isdefined( mate.team_before ) )
        return mate.team_before;

    if ( isdefined( self.team_at ) )
        return self.team_at;

    return mate.origin;
}

team_last( kind )
{
    self endon( "death" );
    level endon( "special_op_terminated" );
    self thread team_steps();

    for (;;)
    {
        wait 0.05;

        // The title ends the match as the time runs out: this is just before. (Tombstone has its turn first.)
        if ( !maps\_utility::is_player_down( self ) || !isdefined( self.laststand_info.bleedout_time ) || self.laststand_info.bleedout_time > 0.16 || self.laststand_info.bleedout_time <= 0 )
            continue;

        if ( maps\_utility::ent_flag( "laststand_pause_bleedout_timer" ) )
            continue;

        // The last one: the title's own end.
        if ( isdefined( maps\_utility::get_other_player( self ).team_isout ) )
            continue;

        self.team_isout = 1;
        self team_out( kind );
        self.team_isout = undefined;
    }
}

team_note( who, text )
{
    one = who maps\_hud_util::createclientfontstring( "hudsmall", 1 );
    one maps\_hud_util::setpoint( "CENTER", undefined, 0, level.revive_hud_base_offset );
    one.hidewheninmenu = 1;
    one settext( text );
    one.color = ( 1, 1, 0.2 );
    one.alpha = 0;
    one fadeovertime( 0.3 );
    one.alpha = 1;
    one thread team_note_end();
    return one;
}

team_note_end()
{
    self endon( "death" );
    level waittill( "special_op_terminated" );

    if ( isdefined( self ) )
        self destroy();
}

team_hush( one )
{
    one thread maps\_specialops::so_hud_pulse_stop();
    one.alpha = 0;
}

// "revived" ends all the title does for one who is down, the time with it; they still count as down, so that the other going down too
// ends the match, and the title stands them up again once that is over (player_laststand_force_down).
team_out( kind )
{
    mate = maps\_utility::get_other_player( self );
    wave = level.team_wave;
    self notify( "revived" );
    self maps\_laststand::player_dying_effect_remove();
    self.down_part2_proc_ran = 1;
    self enableinvulnerability();
    self.ignoreme = 1;
    self disableweapons();
    team_hush( self.revive_text_local );
    team_hush( self.revive_timer_local );
    team_hush( mate.revive_text_friend );
    team_hush( mate.revive_timer_friend );
    mate maps\_coop::friendlyhudicon_disable();
    mine = team_note( self, &"PORT_TEAM_OUT" );
    his = team_note( mate, &"PORT_TEAM_LAST" );
    other = his;
    until = gettime() + 7000;
    self hide();
    solid = self setcontents( 0 );
    eye = spawn( "script_model", self team_behind( mate ) );
    eye setmodel( "tag_origin" );
    eye.angles = ( 12, mate.angles[1], 0 );
    self setstance( "stand" );
    self playerlinktoabsolute( eye, "tag_origin" );
    self freezecontrols( 1 );

    while ( level.team_wave == wave && !level.survival_wave_intermission )
    {
        level.revive_ents[self.unique_id] makeunusable();
        self.health = self.maxhealth;       // no blood on the picture

        if ( isdefined( his ) && ( gettime() > until || maps\_utility::is_player_down( mate ) ) )
        {
            his fadeovertime( 0.2 );
            his.alpha = 0;
            his = undefined;
        }

        eye moveto( self team_behind( mate ), 0.15 );
        eye rotateto( ( 12, mate.angles[1], 0 ), 0.15 );
        wait 0.05;
    }

    self unlink();
    eye delete();
    mine destroy();
    other destroy();
    self setorigin( self team_back( mate ) );
    self setplayerangles( ( 0, mate.angles[1], 0 ) );
    self setcontents( solid );
    self show();
    self freezecontrols( 0 );
    mate maps\_coop::friendlyhudicon_enable();
    self maps\_laststand::player_laststand_revive_self();
    wait 0.3;

    if ( kind > 1 )
        self team_over();
}

// For `self`, behind and a little above the mate.
team_behind( mate )
{
    from = mate.origin + ( 0, 0, 72 );
    to = from - anglestoforward( ( 0, mate.angles[1], 0 ) ) * 120 + anglestoright( ( 0, mate.angles[1], 0 ) ) * 26 + ( 0, 0, 12 );
    hit = bullettrace( from, to, 0, mate );

    if ( hit["fraction"] < 1 )
        to = from + ( to - from ) * max( 0, hit["fraction"] - 0.12 );

    // Where to stand for eyes to be there: one who is down has them low.
    return to - ( 0, 0, self geteye()[2] - self.origin[2] );
}

// As at the first wave: the map's own first guns, no perks; the money stays.
team_over()
{
    foreach ( gun in self getweaponslistprimaries() )
        self takeweapon( gun );

    self.more_third = undefined;
    self.forced_pistol = undefined;
    self maps\_so_survival::give_player_weapon( "weapon_2" );
    self maps\_so_survival::give_player_weapon( "weapon_1" );

    if ( isdefined( self.more_held ) )
        self more_lose( "" );
    else
    {
        self clearperks();

        if ( isdefined( self.perk_icon_hud ) )
            self.perk_icon_hud.icon.alpha = 0;
    }
}
)";
}
#else
std::string survival_team::Main(int) { return {}; }
std::string survival_team::Begin(int, const Sees&, const Sees&) { return {}; }
std::string survival_team::Functions() { return {}; }
#endif
