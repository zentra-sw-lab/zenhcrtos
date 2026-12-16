#!/bin/bash

CURRENT_DIR=`pwd`
LOCAL_DIR=`dirname $0`

PROJECT_PATH=${CURRENT_DIR}
CURRENT_TIME=`date +%Y%m%d%H`

PATCH_DESCRIBE=$1
GIT_REPOSITORY=$2
START_COMMITID=$3
END_COMMITID=$4

PATCH_SOURCE_DIR=${PROJECT_PATH}/patch_source
PATCH_SOURCE_DIR="${PATCH_SOURCE_DIR}"/"${PATCH_DESCRIBE}"_"${CURRENT_TIME}"
mkdir -p $PATCH_SOURCE_DIR

SOURCE_DIR=""
PATCH_DIR=""
GIT_FILE=""
COMMIT_FILE=""
README=""

#
#./build/scripts/create_git_patch.sh "0002-hcrtos-2024.08.y.1-fix-up-hid-issue" "./" "8d99dc49b71b2c951812696eca5e705abdd435ce" "ed3ac74d5bcbdd82879cacc4610074655286d803"
#

function get_help()
{
	echo "Usage:"
	echo "    ./create_git_patch.sh [patch describe] [git repository path] [start commit id] [end commit id]"
	echo ""
	echo "eg:"
	echo "    ./support/scripts/create_git_patch.sh \"Solve the problem of compilation failure\"  \"SOURCE/hc-examples\" xxx xxx"
	echo "    ./support/scripts/create_git_patch.sh \"0002-hcrtos-2024.08.y.1-fix-up-hid-issue\" \"./\" \"8d99dc49b71b2c951812696eca5e705abdd435ce\" \"ed3ac74d5bcbdd82879cacc4610074655286d803\" "
	echo ""
}

function prepare_env_variables()
{
	GIT_REPOSITORY=$1
	START_COMMITID=$2
	END_COMMITID=$3
	SOURCE_DIR=""
	PATCH_DIR=""
	GIT_FILE=""
	COMMIT_FILE=""
	README=""

	SOURCE_DIR=${PATCH_SOURCE_DIR}/source/${GIT_REPOSITORY}
	PATCH_DIR=${PATCH_SOURCE_DIR}/patch/${GIT_REPOSITORY}
	GIT_FILE=${PATCH_SOURCE_DIR}/log.txt
	COMMIT_FILE=${PATCH_SOURCE_DIR}/commit.txt
	README=${PATCH_SOURCE_DIR}/readme.txt

	echo "PATCH_SOURCE_DIR=${PATCH_SOURCE_DIR}"
	echo "SOURCE_DIR=${SOURCE_DIR}"
	echo "PATCH_DIR=${PATCH_DIR}"
	echo "GIT_FILE=${GIT_FILE}"
	echo "COMMIT_FILE=${COMMIT_FILE}"
	echo "README=${README}"

	if [ ! -d $SOURCE_DIR ] ; then
		mkdir -p $SOURCE_DIR
	fi

	if [ ! -d $PATCH_DIR ] ; then
		mkdir -p $PATCH_DIR
	fi
}

function get_commit()
{
	local start_commit=$1
	local end_commit=$2

	if [ -z "$start_commit" ] ; then
		start_commit="HEAD~0"
	fi

	if [ -z "$end_commit" ] ; then
		end_commit="HEAD~0"
	fi

	git log --pretty=format:"%H" --reverse $start_commit...$end_commit > $COMMIT_FILE
	echo " " >> $COMMIT_FILE
	if [ $? -ne 0 ] ; then
		echo "error: get commit falied"
		exit 1
	fi
}

function filter_patch_subproject()
{
	local input=$1

	awk 'BEGIN { RS="diff --git"; ORS="====diff --git" } {print $0 }' $input > $input.step1
	head -n -1 $input.step1 > $input.step2
	sed -i "s/^-- $/====-- /" $input.step2
	awk 'BEGIN { RS="===="; ORS="" } !/-Subproject/ { print $0 }' $input.step2 > $input
	rm $input.step1
	rm $input.step2
}

function get_patch()
{
	local start_commit=$1
	local end_commit=$2

	if [ -z "$start_commit" ] ; then
		start_commit="HEAD~0"
	fi

	if [ -z "$end_commit" ] ; then
		end_commit="HEAD~0"
	fi

	git format-patch $start_commit...$end_commit -o $PATCH_DIR
	if [ $? -ne 0 ] ; then
		echo "error: git patch failed"
		exit 1
	fi
	for f in $(ls $PATCH_DIR) ; do
		filter_patch_subproject $PATCH_DIR/$f
	done
}

function get_patch_source()
{
	local count=0
	local start_commit=$1
	local end_commit=$2

	local commit=""

	get_commit $start_commit $end_commit

	while read line
	do
		count=0

		commit=$line
		git log --oneline --name-only $commit -1 > $GIT_FILE
		if [ $? -ne 0 ] ; then
			echo "error:get_patch_source failed"
			exit 1
		fi

		while read line
		do
			count=$(($count+1))
			if [ $count -eq 1 ] ; then
				echo "first line skip"
			else
				if [ -d $line ] ; then
					echo "ignore directory $line"
				elif [ -f $line ] ; then
					cp --parents $line $SOURCE_DIR
					md5sum $line >> $README
				elif [ ! -f $line ] ; then
					echo "$line not exist"
					if [ ! -f ${PATCH_SOURCE_DIR}/source/remove-deprecated-all.sh ] ; then
						echo "!/bin/bash" > ${PATCH_SOURCE_DIR}/source/remove-deprecated-all.sh
						echo "" >> ${PATCH_SOURCE_DIR}/source/remove-deprecated-all.sh
						chmod +x ${PATCH_SOURCE_DIR}/source/remove-deprecated-all.sh
					fi
					if [ ! -f $SOURCE_DIR/remove-deprecated.sh ] ; then
						echo "!/bin/bash" > $SOURCE_DIR/remove-deprecated.sh
						chmod +x $SOURCE_DIR/remove-deprecated.sh
						echo "cd ./${GIT_REPOSITORY}" >> ${PATCH_SOURCE_DIR}/source/remove-deprecated-all.sh
						echo "./remove-deprecated.sh" >> ${PATCH_SOURCE_DIR}/source/remove-deprecated-all.sh
						echo "cd -" >> ${PATCH_SOURCE_DIR}/source/remove-deprecated-all.sh
						echo "" >> ${PATCH_SOURCE_DIR}/source/remove-deprecated-all.sh
					fi
					echo "[[ -f $line ]] && mv $line $line.deprecated" >> $SOURCE_DIR/remove-deprecated.sh
				fi
			fi
		done < $GIT_FILE
	done < $COMMIT_FILE
}

function collect_new_submodule_source()
{
	local subprj=$1

	if [ ! -d "$subprj" ] ; then
		echo "warning: $subprj is not a valid directory, skip collect source"
		return
	fi

	prepare_env_variables $subprj "" ""
	cp -af $subprj/. $SOURCE_DIR/
	find $SOURCE_DIR -type f | xargs md5sum >> $README
}

function create_patch()
{
	local src_site1="ssh://git@hichiptech.gitlab.com:33888"
	local src_site2="https://hichiptech.gitlab.com:8023"
	local start_commit=$1
	local end_commit=$2
	local top_repo=$(git -C $GIT_REPOSITORY remote -v | head -n1 | awk '{print $2}')
	local top_sdk=$(basename $(echo $top_repo | sed "s#$src_site1/##" | sed "s#$src_site2/##" | sed 's#\.git$##'))
	local revision_start=""
	local revision_end=""
	local sub_project=""
	local subprj=""
	local old_commit=$(git -C $GIT_REPOSITORY log -1 --pretty=%H)
	local old_repo=$GIT_REPOSITORY

	git -C $GIT_REPOSITORY checkout $start_commit
	git -C $GIT_REPOSITORY submodule update --init --recursive
	echo "$start_commit $GIT_REPOSITORY" > ${PATCH_SOURCE_DIR}/revision-start.info
	git -C $GIT_REPOSITORY submodule foreach --recursive "echo \$sha1 \$displaypath >> $PATCH_SOURCE_DIR/revision-start.info"

	git -C $GIT_REPOSITORY checkout $end_commit
	git -C $GIT_REPOSITORY submodule update --init --recursive
	echo "$end_commit $GIT_REPOSITORY" > ${PATCH_SOURCE_DIR}/revision-end.info
	git -C $GIT_REPOSITORY submodule foreach --recursive "echo \$sha1 \$displaypath >> $PATCH_SOURCE_DIR/revision-end.info"
	git -C $GIT_REPOSITORY diff --name-only $start_commit $end_commit -- .gitmodules > ${PATCH_SOURCE_DIR}/gitmodules-diff.info

	rm -f $PATCH_SOURCE_DIR/revision-diff.info
	touch $PATCH_SOURCE_DIR/revision-diff.info

	for subprj in $(awk '{print $2}' $PATCH_SOURCE_DIR/revision-start.info $PATCH_SOURCE_DIR/revision-end.info | sort -u) ; do
		revision_start=$(cat $PATCH_SOURCE_DIR/revision-start.info | awk "{ if (\$2==\"$subprj\") print \$1}")
		revision_end=$(cat $PATCH_SOURCE_DIR/revision-end.info | awk "{ if (\$2==\"$subprj\") print \$1}")
		if [ "x$revision_start" = "x" ] && [ "x$revision_end" != "x" ] ; then
			echo "new-submodule $revision_end $subprj" >> $PATCH_SOURCE_DIR/revision-diff.info
			collect_new_submodule_source $subprj
		elif [ "x$revision_start" != "x" ] && [ "x$revision_end" != "x" ] && [ $revision_start != $revision_end ] ; then
			echo "$revision_start $revision_end $subprj" >> $PATCH_SOURCE_DIR/revision-diff.info
			GIT_REPOSITORY=$subprj
			cd $GIT_REPOSITORY
			prepare_env_variables $subprj $revision_start $revision_end
			get_patch $revision_start $revision_end
			get_patch_source $revision_start $revision_end
			cd -
		fi
	done

	git -C $old_repo checkout $old_commit
	git -C $old_repo submodule update --init --recursive
}

function filter_files()
{
	find ${PATCH_SOURCE_DIR} -name "libhac3dec.a" | xargs -i rm -vf {}
	find ${PATCH_SOURCE_DIR} -name "libheac3dec.a" | xargs -i rm -vf {}
	find ${PATCH_SOURCE_DIR} -name "libac3dec.a" | xargs -i rm -vf {}
	find ${PATCH_SOURCE_DIR} -name "libeac3dec.a" | xargs -i rm -vf {}
	find ${PATCH_SOURCE_DIR} -name "libdca.a" | xargs -i rm -vf {}
	find ${PATCH_SOURCE_DIR} -name "libdcadec.a" | xargs -i rm -vf {}
}

function generate_compressed_file()
{
	rar a -ep1 ${PATCH_SOURCE_DIR}.rar ${PATCH_SOURCE_DIR}
}

if [ "x$PATCH_DESCRIBE" = "x" ] ||  [ "x$PROJECT_PATH" = "x" ] ||  [ "x$GIT_REPOSITORY" = "x" ] ||  [ "x$START_COMMITID" = "x" ] ||  [ "x$END_COMMITID" = "x" ] ; then
	get_help
	exit 1
fi

create_patch $START_COMMITID $END_COMMITID
filter_files
generate_compressed_file
