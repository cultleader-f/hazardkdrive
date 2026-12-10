/*
 * ui_script.cpp -- the tokenizer for .urc and .inc files
 */
#include "ui_local.h"
#include "ui_script.h"

bool UIScript::Load( const char *qpath )
{
	void *buffer = nullptr;
	int length = uii.FS_ReadFile( qpath, &buffer );

	if ( length <= 0 || !buffer )
	{
		if ( buffer )
		{
			uii.FS_FreeFile( buffer );
		}
		return false;
	}

	m_name = qpath;
	m_text.assign( (const char *)buffer, (size_t)length );
	m_pos = 0;
	m_line = 1;
	uii.FS_FreeFile( buffer );
	return true;
}

void UIScript::SkipSpace( bool crossLine )
{
	while ( m_pos < m_text.size() )
	{
		char c = m_text[m_pos];

		if ( c == '\n' )
		{
			if ( !crossLine )
			{
				return;
			}
			m_line++;
			m_pos++;
		}
		else if ( c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v' )
		{
			m_pos++;
		}
		else if ( c == '/' && m_pos + 1 < m_text.size() && m_text[m_pos + 1] == '/' )
		{
			while ( m_pos < m_text.size() && m_text[m_pos] != '\n' )
			{
				m_pos++;
			}
		}
		else if ( c == '/' && m_pos + 1 < m_text.size() && m_text[m_pos + 1] == '*' )
		{
			m_pos += 2;
			while ( m_pos < m_text.size() && !( m_text[m_pos] == '*' && m_pos + 1 < m_text.size() && m_text[m_pos + 1] == '/' ) )
			{
				if ( m_text[m_pos] == '\n' )
				{
					m_line++;
				}
				m_pos++;
			}
			m_pos = m_pos + 2 < m_text.size() ? m_pos + 2 : m_text.size();
		}
		else
		{
			return;
		}
	}
}

bool UIScript::TokenAvailable( void )
{
	SkipSpace( false );
	return m_pos < m_text.size() && m_text[m_pos] != '\n';
}

bool UIScript::GetToken( bool crossLine, std::string &token )
{
	token.clear();
	SkipSpace( crossLine );

	if ( m_pos >= m_text.size() || m_text[m_pos] == '\n' )
	{
		return false;
	}

	if ( m_text[m_pos] == '"' )
	{
		m_pos++;
		while ( m_pos < m_text.size() && m_text[m_pos] != '"' )
		{
			char c = m_text[m_pos++];

			if ( c == '\\' && m_pos < m_text.size() )
			{
				char e = m_text[m_pos];
				if ( e == 'n' )       { token += '\n'; m_pos++; continue; }
				if ( e == 't' )       { token += '\t'; m_pos++; continue; }
				if ( e == '"' )       { token += '"';  m_pos++; continue; }
				if ( e == '\\' )      { token += '\\'; m_pos++; continue; }
			}
			if ( c == '\n' )
			{
				m_line++;
			}
			token += c;
		}
		if ( m_pos < m_text.size() )
		{
			m_pos++; // the closing quote
		}
		return true;
	}

	while ( m_pos < m_text.size() )
	{
		char c = m_text[m_pos];
		if ( c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v' )
		{
			break;
		}
		if ( c == '/' && m_pos + 1 < m_text.size() && ( m_text[m_pos + 1] == '/' || m_text[m_pos + 1] == '*' ) )
		{
			break;
		}
		token += c;
		m_pos++;
	}
	return true;
}

void UIScript::GetLineArgs( std::vector<std::string> &args )
{
	std::string token;

	args.clear();
	while ( GetToken( false, token ) )
	{
		args.push_back( token );
	}
}
