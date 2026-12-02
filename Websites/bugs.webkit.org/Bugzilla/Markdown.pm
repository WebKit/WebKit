# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at http://mozilla.org/MPL/2.0/.
#
# This Source Code Form is "Incompatible With Secondary Licenses", as
# defined by the Mozilla Public License, v. 2.0.

package Bugzilla::Markdown;
use 5.10.1;
use Moo;

# Requirements.pm treats a module with no version as not installed.
our $VERSION = '1.0';

use Encode;
use Mojo::DOM;
use Mojo::Util qw(trim);

has 'markdown_parser' => (is => 'lazy');
has 'bugzilla_shorthand' => (
  is      => 'ro',
  default => sub {
    require Bugzilla::Template;
    \&Bugzilla::Template::quoteUrls;
  }
);

sub _build_markdown_parser {
    require Bugzilla::Markdown::GFM;
    require Bugzilla::Markdown::GFM::Parser;
    return Bugzilla::Markdown::GFM::Parser->new({
      hardbreaks    => 1,
      validate_utf8 => 1,
      safe          => 1,
      extensions    => [qw( autolink tagfilter table strikethrough )],
    });
}

my $MARKDOWN_OFF = quotemeta '#[markdown(off)]';
sub render_html {
  my ($self, $markdown, $bug) = @_;
  my $parser = $self->markdown_parser;

  if ($markdown =~ /^\s*$MARKDOWN_OFF\n/s) {
    my $text = $self->bugzilla_shorthand->(trim($markdown), $bug);
    my $dom = Mojo::DOM->new($text);
    $dom->find('*')->each(sub {
      my ($e) = @_;
      my $attr = $e->attr;
      foreach my $key (keys %$attr) {
        $attr->{$key} =~ s/\s+/ /gs;
      }
    });
    $text = $dom->to_string;
    my @p = split(/\n{2,}/, $text);
    my $html = join("\n", map { s/\n/<br>\n/gs; "<p>$_</p>\n" } @p );
    return $html;
  }

  # Markdown handles ">" quotes itself.
  local $Bugzilla::Template::COLOR_QUOTES = 0;

  # Replace < with \x{FFFD} (special unicode replacement character),
  # and remove \x{FFFD} later.
  $markdown =~ tr/\x{FFFD}//d;
  $markdown =~ s{<(?!https?://)}{\x{FFFD}}gs;

  my @bad_tags               = qw( img );
  my $bugzilla_shorthand     = $self->bugzilla_shorthand;
  # cmark works on raw UTF-8 bytes, so encode what goes in to match the decode
  # of what comes out.
  my $html = decode('UTF-8', $parser->render_html(encode('UTF-8', $markdown)));

  $html =~ s/\x{FFFD}/&lt;/g;
  my $dom = Mojo::DOM->new($html);
  $dom->find(join(', ', @bad_tags))->map('remove');

  $dom->find("a[href]")->grep(\&_is_external_link)->map(attr => rel => 'nofollow');

  # Link shorthand in all text except existing links, which can't nest, and code, where it's part of the code.
  $dom->descendant_nodes->each(sub {
    if ($_->type eq 'text' && !$_->ancestors('a, code')->size) {
      $_->replace(Mojo::DOM->new($bugzilla_shorthand->($_->content, $bug)));
    }
  });
  return $dom->to_string;

}

sub _is_external_link {
  # the urlbase, without the trailing /
  state $urlbase = substr(Bugzilla->params->{'urlbase'}, 0, -1);

  return index($_->attr('href'), $urlbase) != 0;
}


1;
