#!/bin/sh
# Compiles Kotlin files for this Mac's JVM with the compiler Gradle has already downloaded (no kotlinc
# needs to be installed), so the Kotlin twin of the shared code can be checked here without a phone.
#
#   android-app/portcli/kotlinc.sh <output folder> <file.kt or folder> [more]
#   android-app/portcli/kotlin.sh  <output folder> <main class> [arguments]        # runs what was compiled
set -e
OUT="$1"; shift
G="$HOME/.gradle/caches/modules-2/files-2.1"
V=2.4.21
jar() { find "$G/$1" -name "$2" ! -name "*sources*" | sort | tail -1; }
STD="$(jar org.jetbrains.kotlin/kotlin-stdlib/$V 'kotlin-stdlib-*.jar')"
[ -n "$STD" ] || { echo "kotlin-stdlib $V is not in the Gradle cache: build the Android app once" >&2; exit 1; }
CP="$(jar org.jetbrains.kotlin/kotlin-compiler-embeddable/$V 'kotlin-compiler-embeddable-*.jar'):$STD"
CP="$CP:$(jar org.jetbrains.kotlin/kotlin-script-runtime/$V 'kotlin-script-runtime-*.jar')"
CP="$CP:$(jar org.jetbrains.kotlin/kotlin-reflect/$V 'kotlin-reflect-*.jar')"
CP="$CP:$(jar org.jetbrains.kotlin/kotlin-daemon-embeddable/$V 'kotlin-daemon-embeddable-*.jar')"
CP="$CP:$(jar org.jetbrains.kotlinx/kotlinx-coroutines-core-jvm 'kotlinx-coroutines-core-jvm-*.jar')"
CP="$CP:$(jar org.jetbrains/annotations 'annotations-*.jar')"
mkdir -p "$OUT"
exec java -Xmx2g -cp "$CP" org.jetbrains.kotlin.cli.jvm.K2JVMCompiler -no-stdlib -no-reflect -cp "$STD" -jvm-target 17 -nowarn -d "$OUT" "$@"
