#ifndef MUNTI_INTERNAL_H
#define MUNTI_INTERNAL_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "arbo/arbo.h"
#include "bazo/compiler/compiler.h"
#include "bazo/io/io.h"
#include "bazo/list/list.h"
#include "bazo/pool/pool.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/smap/smap.h"
#include "bazo/svec/svec.h"
#include "munti/munti.h"

/* The parts of a build. They are not part of the API. */

/**
 * define MUNTI_PREFIX - The start of the names that are only for munti.
 */
#define MUNTI_PREFIX "MUNTI_"

/**
 * struct munti_files - A list of files.
 * @v:  The files.
 * @nr: Number of files.
 */
struct munti_files {
	struct munti_file **v;
	size_t nr;
};

/**
 * struct munti_record - The last run of the commands that made a file.
 * @hash:    The hash of the commands.
 * @time:    The time of the file when the commands ended.
 * @headers: The files whose names were in the depfile.
 */
struct munti_record {
	uint64_t hash;
	struct bazo_time time;
	struct munti_files headers;
};

/**
 * struct munti_file - A file or a directory.
 * @path:     Its path in the normal form. Each path has only one
 *            struct munti_file.
 * @rule:     The rule that makes it, or NULL.
 * @record:   What the state file has about it, or NULL.
 * @nr:       The number of its name in the state file, counted from 1. 0 when
 *            the state file does not have the name.
 * @is_known: 1 when munti_stat() has set the fields after it.
 * @err:      0, or the error of bazo_stat().
 * @is_dir:   1 when it is a directory.
 * @time:     The time of its last change.
 * @is_new:   1 when a rule made it in this build.
 */
struct munti_file {
	const char *path;
	struct munti_rule *rule;
	const struct munti_record *record;
	size_t nr;
	int is_known;
	int err;
	int is_dir;
	struct bazo_time time;
	int is_new;
};

/**
 * enum munti_mark - What munti_plan() did with a rule.
 * @MUNTI_NEW:     Nothing yet.
 * @MUNTI_VISITED: It looks at the files that the rule needs.
 * @MUNTI_PLANNED: The rule is in the plan.
 */
enum munti_mark {
	MUNTI_NEW,
	MUNTI_VISITED,
	MUNTI_PLANNED
};

/**
 * struct munti_rule - A rule: a block that says how to make files.
 * @link:       The link in @rules of struct munti.
 * @planned:    The link in @plan of struct munti, and later in a list of
 *              munti_run().
 * @node:       Its node in the final tree.
 * @tgt:        The files in its `tgt`.
 * @dep:        The files that it needs. Set when the rule is in the plan.
 * @mark:       What munti_plan() did with it.
 * @users:      The rules in the plan that need it (struct munti_use).
 * @nr_needs:   How many times it is in the @users of a rule that has not ended.
 * @is_waiting: 1 when munti_run() came to the rule, but it could not start yet.
 */
struct munti_rule {
	struct bazo_list link;
	struct bazo_list planned;
	const struct arbo_node *node;
	struct munti_files tgt;
	struct munti_files dep;
	enum munti_mark mark;
	struct bazo_list users;
	size_t nr_needs;
	int is_waiting;
};

/**
 * struct munti_use - A rule that needs another rule to end first.
 * @link: The link in @users of the other rule.
 * @rule: The rule.
 */
struct munti_use {
	struct bazo_list link;
	struct munti_rule *rule;
};

/**
 * struct munti - A build.
 * @opts:       The options.
 * @msg:        Gets the message of an error, or NULL.
 * @pool:       The memory of the files, the rules and the records.
 * @tree:       The node tree.
 * @final:      The final tree.
 * @last:       The node where arbo evaluated a line last, see munti_eval().
 * @last_file:  The file with this line, or NULL.
 * @last_line:  The number of this line.
 * @files:      The files (struct munti_file), by path.
 * @rules:      The rules, in the order of the final tree.
 * @plan:       The rules to run, each one after the ones that it needs.
 * @state_path: The path of the state file: `${O}/munti.state`.
 * @state:      The state file, or NULL when it is not open yet.
 * @nr_names:   Number of names that are in the state file.
 */
struct munti {
	const struct munti_opts *opts;
	struct bazo_sbuf *msg;
	struct bazo_pool pool;
	struct arbo_node *tree;
	struct arbo_node *final;
	const struct arbo_node *last;
	const struct arbo_file *last_file;
	size_t last_line;
	struct bazo_smap files;
	struct bazo_list rules;
	struct bazo_list plan;
	const char *state_path;
	FILE *state;
	size_t nr_names;
};

/**
 * munti_error() - Write the message of an error.
 * @m:   The build.
 * @err: The code of the error.
 * @fmt: printf() format of the message.
 * @...: Arguments for @fmt.
 *
 * Return: @err, or MUNTI_ENOMEM when the message cannot be written.
 */
int munti_error(struct munti *m, int err, const char *fmt, ...)
	BAZO_PRINTF(3, 4);

/**
 * munti_error_at() - Write the message of an error in a line of a rule.
 * @m:    The build.
 * @err:  The code of the error.
 * @node: The node of the rule.
 * @line: The line.
 * @fmt:  printf() format of the message.
 * @...:  Arguments for @fmt.
 *
 * The message has the place of @line, as the messages of arbo, and then the
 * name of the rule, see munti_error_for().
 *
 * Return: as munti_error().
 */
int munti_error_at(struct munti *m, int err, const struct arbo_node *node,
		   const struct arbo_line *line, const char *fmt, ...)
	BAZO_PRINTF(5, 6);

/**
 * munti_error_for() - Add the name of a rule to the message of an error.
 * @m:    The build.
 * @err:  The code of the error.
 * @node: The node of the rule. Nothing is added for the root.
 *
 * Adds "  for 'app.log'" on a new line. For a rule that munti added for a
 * file, it also has the place of the line with this file.
 *
 * Return: as munti_error().
 */
int munti_error_for(struct munti *m, int err, const struct arbo_node *node);

/**
 * munti_set_values() - Put the values of the options into the node tree.
 * @m: The build.
 *
 * Return: 0, or a MUNTI_E* code.
 */
int munti_set_values(struct munti *m) BAZO_MUST_CHECK;

/**
 * munti_add_rules() - Add a rule for each file that a stem rule makes.
 * @m: The build.
 *
 * Changes the node tree. It evaluates nothing. After it, the tree has no stem
 * rules.
 *
 * Return: 0, or MUNTI_ENOMEM.
 */
int munti_add_rules(struct munti *m) BAZO_MUST_CHECK;

/**
 * munti_eval() - Evaluate the node tree into the final tree.
 * @m: The build. It gets @final and @state_path.
 *
 * Return: 0, or a MUNTI_E* code.
 */
int munti_eval(struct munti *m) BAZO_MUST_CHECK;

/**
 * munti_get_file() - Get the file with a path.
 * @m:    The build.
 * @path: The path.
 *
 * Return: the file, or NULL when memory runs out.
 */
struct munti_file *munti_get_file(struct munti *m, const char *path);

/**
 * munti_stat() - Get the time of a file.
 * @f: The file.
 *
 * Asks the system only once for each file, until @is_known is 0 again.
 *
 * Each new file in a directory changes the time of the directory. So a
 * directory that a rule made has the time when its commands ended.
 *
 * Return: 0, or the error, for example MUNTI_ENOENT.
 */
int munti_stat(struct munti_file *f);

/**
 * munti_get_files() - Get the files in the lines of a key of a rule.
 * @m:     The build.
 * @node:  The node of the rule.
 * @key:   The key, for example "dep". The rule can be without it.
 * @files: Gets the files. It is empty before the call.
 *
 * Return: 0, or MUNTI_ENOMEM.
 */
int munti_get_files(struct munti *m, const struct arbo_node *node,
		    const char *key, struct munti_files *files)
	BAZO_MUST_CHECK;

/**
 * munti_find_rules() - Find all rules in the final tree.
 * @m: The build.
 *
 * Return: 0, or MUNTI_ENOMEM.
 */
int munti_find_rules(struct munti *m) BAZO_MUST_CHECK;

/**
 * munti_plan() - Put the rules for the targets of the options into the plan.
 * @m: The build.
 *
 * Return: 0, or a MUNTI_E* code.
 */
int munti_plan(struct munti *m) BAZO_MUST_CHECK;

/**
 * munti_run() - Run the commands of the rules in the plan.
 * @m: The build. @plan is empty after the call, except after an error.
 *
 * Return: 0, or a MUNTI_E* code. No command runs any more.
 */
int munti_run(struct munti *m) BAZO_MUST_CHECK;

/**
 * munti_read_depfile() - Read the names in a depfile.
 * @path:  Path of the depfile. It has the format of GCC.
 * @names: The names are added at the end.
 *
 * Return: 0, or a MUNTI_E* code.
 */
int munti_read_depfile(const char *path, struct bazo_svec *names)
	BAZO_MUST_CHECK;

/**
 * munti_read_state() - Read the state file of the last build.
 * @m: The build. Its files get their @record.
 *
 * It is not an error when there is no state file, or when a part of it is
 * wrong. Then munti runs the commands again.
 *
 * Return: 0, or MUNTI_ENOMEM.
 */
int munti_read_state(struct munti *m) BAZO_MUST_CHECK;

/**
 * munti_drop_record() - Write that the record of a file does not count.
 * @m: The build.
 * @f: The file. Its rule starts its commands now. A file without a record
 *     does not need this, and nothing is written.
 *
 * Without this, a directory would keep its old record when a command fails.
 *
 * Return: 0, or a MUNTI_E* code.
 */
int munti_drop_record(struct munti *m, struct munti_file *f) BAZO_MUST_CHECK;

/**
 * munti_write_record() - Write the record of a file to the state file.
 * @m: The build.
 * @f: The file. Its rule has made it now, and munti_stat() knows it. It gets
 *     the record.
 * @r: The record. This function sets its @time.
 *
 * The first write of a build makes a new state file, with one record for each
 * file. After it, munti only adds lines.
 *
 * Return: 0, or a MUNTI_E* code.
 */
int munti_write_record(struct munti *m, struct munti_file *f,
		       struct munti_record *r) BAZO_MUST_CHECK;

#endif
