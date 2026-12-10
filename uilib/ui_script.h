/*
 * ui_script.h -- the tokenizer for .urc and .inc files
 *
 * Ritual's Script class, reduced to what the .urc files need: tokens are
 * separated by white space, "quoted strings" keep their spaces and take the
 * \n \t \" \\ escapes, and line and block comments are skipped. A keyword's
 * arguments are the tokens that follow it on the same line.
 */
#pragma once

#include <string>
#include <vector>

class UIScript
{
public:
	// reads qpath through the engine; false if the file is missing or empty
	bool Load( const char *qpath );

	// true if another token follows on the current line
	bool TokenAvailable( void );

	// the next token, on any line if crossLine, else only on the current line;
	// false at the end of the file (or of the line)
	bool GetToken( bool crossLine, std::string &token );

	// the rest of the current line's tokens
	void GetLineArgs( std::vector<std::string> &args );

	const char *Name( void ) const { return m_name.c_str(); }
	int Line( void ) const { return m_line; }

private:
	// skips spaces and comments; stops at a newline unless crossLine
	void SkipSpace( bool crossLine );

	std::string m_name;
	std::string m_text;
	size_t      m_pos = 0;
	int         m_line = 1;
};
