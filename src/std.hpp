//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

/*
                     ..=.*~:.::*....::=~: .~...:::...:.=*
                :~..  :^([}}>*):[~^>>)}(}>#)
##[(((>)[[^ .: ..
            ....*~=)>>}[(^}>#}#%%%%##%##(%#@%#@@@}@@%[}%%))>:~. ~*
          ~. ^*^>)(}#}%%}}[[}%@%%%@%%##@%%#[@@@@%#@%([^)}([~)*^}>..:
        .. )=*(}#[>^%#%}}#%#}@@@#@%@@%%@%@@@%@@@@%@@%@#%@@@%}})(*(~ .
       ..:~^^^}([^^#}^%#%%@@%@@@@@@@@@@@@@@@@@@@@@@@@@@@}@}}}}*(=>^~ .*
      . .>~=^)>^}(#)
#^>[}#@@@@@>=*.:.*.^=)~==.~=(@%}@@%%%@@#@@@%(}##^..:
       .~*%#[%@}###}}(%#@%[.:*** : ....:.:*#[)((=((=.%@@@@%%#@%@(%%(>=.
     :.^~^}([%%%#%@#@%%@}=::.>(~.^**>>(^:}(:(>}*%#.([ *^#@@@@#@@@%(#^(~.:
    :. >^[>((##%%#%#%...:.  ::~:. ... >.:>.. ....= .[#:%%=):~%%@[#[^)=~.
     ::)}~}%[[)(%%@@>..~^^**)~*^=>).=:.% .   .. * :=%. #}#@(@[~@@}#(#==:..
    ..[*=###@@@@@=~..~.... >>=^})}}(:(}::[* ~=:)=~~~~}>(%#[[>[[.%@#}}}>* :
    . =^%#%%@#::.::)~*:::=.~:.=^##%>#(~.^>~^:::.[%%%(((()**(^^) >@@@@%=* :
    :.}((@))>%#(:*~:.:^>: ))~.^[}^^}}(>[()..}}.   .     . ..}~>.)@@@}#>=::
    ~ ))([>#%*..~.=(^):(=~~~=.~~.^*=~(> .:%)       ~=.*#%%@%:=~.@%%}[([).:
    :~(~([#..=...:.:.[)>#}. ^(:.:*...=~:.:%.   .  .>.~%@%@#@%  }@}[#^>)
#~.
    ~ ))[##>..>=^ * :...=..:.:^~~~==.=.[)^% ..  .:: .#@%@%%%@ (%%#}#@[#>..
    : >^>~~..~^ .~)*:)> ~~^ >}).:.~^..^:~(^%  **. ..^@@@%@@%@%@#(#@@#[=(~=
    : *=::... :.(~ :. =>..:=~.: =~... .~^==~#. ~^) ~ @[@@([(#(#@@%#[))()
    . ^  ..~: >.  . ..: .)=(^=}^..>.^:.~=~~=.:@. }# ).@#@@@@@%@@@##@%%#}..
    .~.:.. ....:..~)^^ *(>. .= [:~>.~. ..:~:==~^}: ..%##@%}}#}#[%(@@#### =
    : >()=)):.=.:~*:::>)::~:[ >> ~. .=: .     ...*%:  >^%@@#[%@%@@#)^^*) .
     :*. .>>.#[)>): ::=::~):: : .) ^~     ..  (=~=**%.@.*@@@@(%}[[>#%)~).*
    .  ):>=[}~>((~().=.*:: ^(**.^  (. ~ ~  .:}@%#@@. ^([ @@%@@@#@%^)^)(~ ~
    : :.:~= (=*=^~)~.. >=.(~^[*. .=:.:.  .  .:%%@@@@@. :}@@%((}[#>[>=))^.*
    ::~*~:.~= >=.()~>..:~~=::  .*:  .:)~ ~..~%@%@@%}%@@@%@#}%[#}}(:*>^)..*
    :. .=: .:)*~:[~*(  :.: .  :*=  =*..):: ^..*#})%%%%}##[##[[#^^*)^~(=  *
     . ..^. ^=*(^^:>~  :>.*>^ ^(=~ *^=~..^): ..:#(}[>[%}}#}[)}^~~=:=^^= .
     :  ~.=:..=:=.~. .*.  *...*^ ~>    = ~=~.: ..~>}>}[^)[>}(##%[>(=~) ~.
      ..==.=:~..=~*: . ..:.~:.~.*.:^. ..>^:~>.~ .):*%%^~^>})*~~>>=:.^) .
       . .=.:...::~ .= .^~. ).~:*:)>): =[(~ ..= .:=>~>^=^~=*^*=~:~~*.
        .. *::.*.* .:...==~:...=...>^:.::*> . .~=.:~>[*^=:^^*..>=^. .:
         .. ..:.**=.:: . ~^=: ~^. ~   .:: . .:.=~:.=::=:.*[>==^~*   *
           : . ~.^*=*~..*^=**::~   :~: :~..: : :=.*~.:== ~:.~^:   =
             *    ^>>~:==.=~===:>:~::  ~.:~..=~.===*.:).=>~.   ::
                >=  .. .  . ..   ...              :..   :  .:*
                         ~* .  ~ *^= =:~  ~::(^~:= ~=~
*/

// types FIRST
#include "bits/__posix_types.hpp"
#include "concepts.hpp"
#include "type_traits.hpp"
#include "types.hpp"

// comptime
#include "bits/__arch.hpp"
#include "bits/__ctasserts.hpp"

#include "cmalloc.hpp"
#include "defs.hpp"

#include "alloc.hpp"

#include "match.hpp"
#include "range.hpp"

#include "attributes.hpp"

#include "endian.hpp"

// includes sleeps through sync/pause

// exceptions
#include "errno.hpp"
#include "except.hpp"

#include "version.hpp"

// NOTE: Phase 4 dropped io/__std.hpp, linux/sys/signal.hpp and syscall.hpp from this umbrella.
// A syscall is no longer part of micron's public surface -- micron::port:: is the OS seam, and on
// a kernel or bare-metal backend there is no syscall to expose. Include port/port.hpp for it.

typedef void (*sig_t)(int);
#define __MICRON_SELF_ASSIGNMENT_GUARD

template<typename T>
  requires micron::is_integral_v<T>
constexpr byte
B(T t)
{
  return (t);
}

template<typename T>
  requires micron::is_integral_v<T>
constexpr byte
KB(T t)
{
  return (t << 10);
}

template<typename T>
  requires micron::is_integral_v<T>
constexpr byte
MB(T t)
{
  return (t << 20);
}

template<typename T>
  requires micron::is_integral_v<T>
constexpr byte
GB(T t)
{
  return (t << 30);
}

namespace mc = micron;
